#include "mPostCorpusUiHelpers.h"   // qDbByName/qCurrentPostDb 过渡折回（X1 1c；1d 末随 db 消亡）
#include "mPostExportWord.h"

#include <QFileDialog>
#include <QFile>
#include <QIODevice>
#include <QFont>
#include <QDesktopServices>
#include <QFontMetrics>
#include <QRect>
#include <QScreen>
#include <QGuiApplication>
#include <QPixmap>
#include <QDateTime>
#include <QProcess>
#include <QCheckBox>
#include <QComboBox>
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QTimer>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QTextEdit>
#include <QVBoxLayout>
#include <algorithm>
#include <math.h>
#include <QBuffer>

#include "mCommonFunctions.h"
#include "mOtherFunction.h"
#include "mReportPictureDialog.h"
#include "mOutputMessage.h"
#include "mGlobalSignals.h"
#include "mAppConfiguration.h"
#include "mIMxdbFile1.h"
#include "../IOFile/mIOFileManager.h"//前IOFile版（MechIOFile命名空间；与PostIOFile同名头区分）
#include "mPropertyBase.h"
#include "mPostAgaModelBuilder.h"
#include "AltairResultIO/aga_data.h"
#include "AltairResultIO/aga_writer.h"
#include "mMaterialManager.h"
#include "mMaterialBase.h"
//#include "pythonCpp.h"
#include "mCaseManager.h"
#include "mCaseBase.h"
#include "mBaseData.h"
#include "mContactBase.h"
#include "mConnectorBase.h"
#include "mConnectorManager.h"
//#include "mDataList.h"
#include "PreViewportWidget.h"
#include "mxr/view/REBUILD_PostRender.h"
#include "mxr/view/REBUILD_PostRend.h"
// S5 门面直接替换：会话头已删除（REBUILD_PostRenderSession 转私有宿主）——
// 值类型经 mxr/view/REBUILD_PostRender.h（内含 REBUILD_PostRenderTypes.h）带入
#include "mMechGlobalSignals.h"
#include "mPostInfoHub.h"
#include "mPost3DResult.h"              //cloudResultPanel：浮层实时动画帧域（录制范围源）
#include "mPostRealtimeAnimWidget.h"    //AnimMode 形态判定（参数化档不支持 seekFrame 录制）

// P4-b 中稳组 T4（2026-11-17）：导出 Word 面板"结果信息"四读点（总帧数/帧模型
// 句柄/节点总数/单元总数）从旧数据结构 db（mPostDataBase/mPostModelData 直访）
// 换源到查询接口 q（postbridge::PostCorpusQuery 薄壳，findPostCorpusQuery 发放
// 面领取，全程只读）。q 无效（native/vtk 语料没走 mxdb 新链导入，无桥会话）时
// 回落旧 db 读保行为，兜底读点行号入任务报告留守账。H3D 导出（exportAnimationH3D）
// 已改走"结果库取数 → NativeReadersIO/mIONativeH3dExport 适配层 → MxNativeReaders
// 流式写出"，不再经 db 与 AGA 老路线。换源点旁挂影子探针 PANEL_PROBE 比对新旧值
//（MXPANEL_SHADOW 开关，收口批统一拆）。
#include "mIMxdbFileNewChain.h"          // findPostCorpusQuery（db 键发放面）
#include "PostBridge/PostCorpusQuery.h"  // q 薄壳查询接口（帧族/部件族）

// H3D 数据导出（动画格式 = H3D）：适配层两阶段接口 + 按码查表的文案；FR-14 的模态
// 进度窗口与预检期输入屏蔽件在本文件匿名命名空间内
#include "NativeReadersIO/mIONativeH3dExport.h"
#include <QCloseEvent>
#include <QDialog>
#include <QEvent>
#include <QMessageBox>
#include <QPointer>
#include <QProgressBar>
#include <new>

// B1b(M6/V-3)：录制驱动点帧就绪检查（R9 任务二清单项——渐进装载×录制竞态窗口
// 整改）。过渡期录制链保留外壳 getAnimationWindow（G7 record 阶段一 stub，禁迁
// 移），驱动点空判升级为就绪检查：范围内存在未就绪帧即拒绝录制（未就绪帧会截
// 到上一帧陈旧画面——R8 实证）。返回 true=就绪可录（无会话/无装载能力时放行，
// 维持 legacy 装载态现状）
static int firstNotReadyFrame(REBUILD_PostRend* postRend, int firstFrame, int lastFrame)
{    // S5 门面直接替换：getSession()→getPostRender()（返回 shared_ptr 门面，恒在）；
    // FrameLoadState 改 mxr 作用域（REBUILD_PostRenderTypes.h）。录制链本体
    //（getAnimationWindow 保留路径）按裁定零改动。返回首个未就绪帧号（-1=全部就绪）
    auto session = postRend->getPostRender();
    for (int f = qMax(1, firstFrame); f <= lastFrame; ++f)
    {
        if (session->frameLoadState(f) != mxr::FrameLoadState::Ready)
            return f;
    }
    return -1;
}

static bool checkRecordFramesReady(REBUILD_PostRend* postRend, int firstFrame, int lastFrame)
{
    const int notReady = firstNotReadyFrame(postRend, firstFrame, lastFrame);
    if (notReady > 0)
    {
        MxFunctions::mGlobalSignals::getInstance()->outputMessageSig(2,
            QString("帧 %1 数据未就绪（渐进装载中），请稍后重试录制").arg(notReady), true);
        return false;
    }
    return true;
}
//#include "mOutputDatabase.h"
//#include "mPostDatabaseSingleton.h"
#include "mPostExportWordData.h"
#include "mDataList.h"
#include "mPostReportContext.h"
#include "mPostReportRenderer.h"
#include "mPostExportAPIRegistrar.h"

using namespace MIOFile;
using namespace MAppConfiguration;
using namespace MechPreData;
using namespace PropertyData;
using namespace MaterialData;
using namespace MxFunctions;
using namespace CaseData;
using namespace ConnectorData;
using namespace ContactData;

// ===== H3D 数据导出（动画格式 = H3D）的界面侧件 =====
// 口径：02-设计方案 §3.2~§3.8。失败/取消/提示文案一律经适配层按码查表
//（NativeReadersIO/mIONativeH3dExport），本文件不拼接失败文案。
//
// FR-14 机制（进度窗口与取消，02 v0.7 / 复审 V-3）：结果库要求 GUI 线程访问，导出不能搬到
// 工作线程，改为在适配层的检查点泵事件：
//   - 进度窗口自预检的首个 stage=0 检查点（元数据级检查全部通过之后、任何读文件动作之前）
//     创建并显示，第 1 行显示拟定文件名（时间戳此刻取定一次，ST-7 沿用），show() 后立即泵
//     一次；窗口出现前没有泵点，元数据级检查瞬时完成；窗口出现后由其模态属性屏蔽主窗口
//     输入（不再有应用级输入过滤，等待光标不再单独出现）；
//   - 确定态进度总量 = 预检帧数 + 写出帧数（2N），全程只增不减；预检期文案"正在准备导出
//     数据"，写出期"正在写出文件"，收尾"正在完成文件…"，成功出口先置 100% 再关窗；
//   - 检查点细化：预检的位移行数核对每个轴分量查询之后、ST-4e 每次查询之后、写出前各一次；
//     取消的三入口只置请求位，下一个检查点读到后经适配层以取消信号中止库写出，库的原子
//     落盘删除临时文件、不动目标；
//   - 确认框叠于进度窗口之上（模态层叠，S6 冒烟确认焦点与输入）；
//   - 取数走 ST-2 快照（按登记的变量/分量/层/复部显式查询），泵事件派发的定时器即使推进了
//     动画也不改变导出数据（04 S-8）；点击时在播的动画自 ST-2 起暂停、收尾恢复（N-29）。
namespace
{
    using MIOFile::H3dExportCode;
    using MIOFile::H3dExportFailure;

    void h3dOutput(int level, const QString& text)
    {
        // 等级沿用视频导出：0 普通 / 1 提示 / 2 错误（02 §3）；调用方式与视频提示一致
        MxFunctions::mGlobalSignals::getInstance()->outputMessageSig(level, text, true);
    }

    H3dExportFailure h3dFailureOf(H3dExportCode code)
    {
        H3dExportFailure failure;
        failure.code = code;
        return failure;
    }

    int h3dLevelOf(H3dExportCode code)
    {
        if (code == H3dExportCode::Cancelled)
            return 0;   // 取消 = 用户主动，等级 0，文案不含"失败"
        if (code == H3dExportCode::Busy)
            return 1;
        return 2;       // 失败恒为等级 2
    }

    // 检查点泵事件：先派发已投递事件，再处理一轮事件循环（重绘、定时器、进度窗口输入）
    void h3dPumpEvents()
    {
        QCoreApplication::sendPostedEvents(nullptr, 0);
        QCoreApplication::processEvents(QEventLoop::AllEvents);
    }

    // FR-14 进度窗口（02 v0.7 §3.8 / 复审 V-3）：模态对话框，居中于主窗口，只在 H3D 导出
    // 期间存在——自预检的首个 stage=0 检查点（元数据级检查全部通过之后、任何读文件动作
    // 之前）创建并显示，第 1 行随即显示拟定文件名（时间戳此刻取定一次，ST-7 沿用；仅在
    // 同秒重名须追加序号时更新）。确定态进度总量 = 预检帧数 + 写出帧数（2N），全程只增
    // 不减。取消的三入口（"取消"按钮 / Esc / 标题栏关闭）都只置取消请求并转入"正在取消…"，
    // 窗口保持到导出函数收尾统一关闭；不二次确认（取消只是放弃本次导出，不破坏任何已有
    // 数据）。主窗口的输入屏蔽由本窗口的模态属性承担，不另设应用级输入过滤，也不再出现
    // 等待光标（02 v0.7，复审 V-3 第 2、3 点）。
    class H3dProgressDialog : public QDialog
    {
    public:
        H3dProgressDialog(const QString& fileName, QWidget* parent)
            : QDialog(parent)
        {
            setObjectName(QStringLiteral("H3dProgressDialog"));
            setWindowTitle(QStringLiteral("导出 H3D"));
            setWindowModality(Qt::ApplicationModal);   // 主窗口输入被屏蔽；其他应用程序不受影响
            auto* layout = new QVBoxLayout(this);
            _fileLabel = new QLabel(this);
            setFileName(fileName);                     // 第 1 行：拟定文件名（V-3 第 7 点）
            _scopeLabel = new QLabel(this);
            _stageLabel = new QLabel(this);
            _bar = new QProgressBar(this);
            _bar->setObjectName(QStringLiteral("progressBar_h3d"));
            _cancel = new QPushButton(this);
            _cancel->setObjectName(QStringLiteral("pushButton_h3dCancel"));
            _cancel->setText(QStringLiteral("取消"));
            auto* buttons = new QHBoxLayout;
            buttons->addStretch(1);
            buttons->addWidget(_cancel);
            layout->addWidget(_fileLabel);
            layout->addWidget(_scopeLabel);
            layout->addSpacing(12);
            layout->addWidget(_stageLabel);
            layout->addWidget(_bar);
            layout->addSpacing(12);
            layout->addLayout(buttons);
            _stageLabel->setText(QStringLiteral("正在准备导出数据…"));
            connect(_cancel, &QPushButton::clicked, this, &H3dProgressDialog::requestCancel);
        }

        // 第 1 行：拟定/实际文件名（只显示文件名，完整路径在完成提示里）；ST-7 同秒重名
        // 追加序号时更新为实际文件名
        void setFileName(const QString& fileName)
        {
            _fileLabel->setText(QStringLiteral("正在导出: ") + fileName);
        }

        // 第 2 行：工况 【工况名】；帧 【a】~【b】（共 N 帧）——预检完成后回填
        void setScopeText(const QString& scope)
        {
            _scopeLabel->setText(scope);
        }

        // 预检阶段（确定态，02 v0.7 RB-5）：正在准备导出数据: 帧 i / N（p%）——总量 2N 中
        // 预检占 0~N，每完成一帧推进一格
        void setPreflightProgress(int done, int total)
        {
            if (_cancelled)
                return;
            _totalFrames = qMax(_totalFrames, total);
            _preDone = qMax(_preDone, qBound(0, done, _totalFrames));
            updateStage(QStringLiteral("正在准备导出数据"), _preDone);
        }

        // 写出阶段（取数与写出按帧交替）：正在写出文件: 帧 i / N（p%）——占 N~2N；
        // 取数若与写出分属两个先后阶段，文案由适配层按帧交替形态合并为本阶段
        void setWriteProgress(int done, int total)
        {
            if (_cancelled)
                return;
            _totalFrames = qMax(_totalFrames, total);
            _writeDone = qMax(_writeDone, qBound(0, done, _totalFrames));
            updateStage(QStringLiteral("正在写出文件"), _writeDone);
        }

        // 收尾（02 v0.7 / 复审 SB-4）：成功出口先把进度置 100% 再关闭窗口
        void setFinishing()
        {
            if (_cancelled)
                return;
            const int n = qMax(_totalFrames, 1);
            _preDone = n;
            _writeDone = n;
            _bar->setRange(0, 100);
            _bar->setValue(100);
            _stageLabel->setText(QStringLiteral("正在完成文件…"));
        }

        // 点击后立即置灰按钮并把阶段文案改为"正在取消…"，进度条保持当前值，待导出收尾后窗口关闭
        void requestCancel()
        {
            if (_cancelled)
                return;
            _cancelled = true;
            _cancel->setEnabled(false);
            _stageLabel->setText(QStringLiteral("正在取消…"));
        }

        bool isCancelRequested() const
        {
            return _cancelled;
        }

    public slots:
        void reject() override   // Esc = 取消；窗口不关闭，待导出收尾
        {
            requestCancel();
        }

    protected:
        void closeEvent(QCloseEvent* event) override   // 标题栏关闭 = 取消
        {
            event->ignore();
            requestCancel();
        }

    private:
        // 百分比 = (预检已完成 + 写出已完成) ÷ 2N，向下取整、只增不减；i = 正在处理的帧
        // 序号（自 1 起），【i】/【N】是本阶段内的帧位置，【p】是全程进度
        void updateStage(const QString& stage, int done)
        {
            const int n = qMax(_totalFrames, 1);
            const int percent = (_preDone + _writeDone) * 100 / (2 * n);
            _bar->setRange(0, 100);
            _bar->setValue(qMax(_bar->value(), percent));
            _stageLabel->setText(QStringLiteral("%1: 帧 %2 / %3（%4%）")
                                     .arg(stage)
                                     .arg(qMin(done + 1, n))
                                     .arg(n)
                                     .arg(percent));
        }

        QLabel* _fileLabel{};
        QLabel* _scopeLabel{};
        QLabel* _stageLabel{};
        QProgressBar* _bar{};
        QPushButton* _cancel{};
        int _preDone{ 0 };
        int _writeDone{ 0 };
        int _totalFrames{ 0 };
        bool _cancelled{ false };
    };

    // 进度窗口第 2 行：工况 【工况名】；帧 【a】~【b】（共 N 帧）；单帧写 帧 【a】（共 1 帧）
    QString h3dScopeText(const MIOFile::H3dExportPreflight& preflight)
    {
        QString text = QStringLiteral("工况 ") + preflight.caseName + QStringLiteral("；帧 ") +
                       QString::number(preflight.frames.front());
        if (preflight.frames.size() > 1)
            text += QStringLiteral("~") + QString::number(preflight.frames.back());
        return text + QStringLiteral("（共 ") +
               QString::number(static_cast<int>(preflight.frames.size())) + QStringLiteral(" 帧）");
    }

    // 02 §3.4 不支持单元确认框：标题"导出 H3D"、警告图标、模态、居中于主窗口；「继续导出」为
    // 默认焦点（Enter = 继续），Esc / 关闭 = 取消（N-2）。返回 true = 继续导出。
    bool h3dConfirmSkip(QWidget* parent, const MIOFile::H3dExportPreflight& preflight)
    {
        int total = 0;
        for (const auto& row : preflight.skipped)
            total += row.count;
        QMessageBox box(parent);
        box.setObjectName(QStringLiteral("H3dSkipConfirmBox"));
        box.setIcon(QMessageBox::Warning);
        box.setWindowTitle(QStringLiteral("导出 H3D"));
        box.setTextFormat(Qt::PlainText);
        box.setText(QStringLiteral("当前模型含 H3D 导出不支持的单元，共 %1 个，将被跳过（不写出）：").arg(total));
        // 一行一个具体类型：【单元类型显示名】（【类别】）  【数量】 个；最多 8 行，超出合并为
        // "其他 K 类共 M 个"（行序由适配层按四类顺序、同类数量降序排好）
        QStringList lines;
        const int rowCount = static_cast<int>(preflight.skipped.size());
        // 恰好 8 类也列满 8 行；超过 8 类列前 7 行、其余合并为"其他 K 类共 M 个"
        //（02 v0.7 §3.4 / 复审 V-7：原实现恰好 8 类时第 8 行既不显示也不并入合并行）
        const int listedRows = rowCount > 8 ? 7 : rowCount;
        for (int i = 0; i < listedRows; ++i)
        {
            const MIOFile::H3dSkipTypeRow& row = preflight.skipped[i];
            lines << QStringLiteral("%1（%2）  %3 个")
                         .arg(row.displayName, MIOFile::h3dExportCategoryName(row.category))
                         .arg(row.count);
        }
        if (rowCount > 8)
        {
            int kinds = 0;
            int merged = 0;
            for (int i = 7; i < rowCount; ++i)
            {
                ++kinds;
                merged += preflight.skipped[i].count;
            }
            lines << QStringLiteral("其他 %1 类共 %2 个").arg(kinds).arg(merged);
        }
        box.setInformativeText(
            lines.join(QLatin1Char('\n')) + QStringLiteral("\n\n") +
            QStringLiteral("其余 %1 个单元正常写出，被跳过单元的节点仍保留。确认跳过以上单元并继续导出？")
                .arg(preflight.writableCount));
        QPushButton* cont = box.addButton(QStringLiteral("继续导出"), QMessageBox::AcceptRole);
        cont->setObjectName(QStringLiteral("pushButton_h3dContinue"));
        QPushButton* cancel = box.addButton(QStringLiteral("取消"), QMessageBox::RejectRole);
        cancel->setObjectName(QStringLiteral("pushButton_h3dCancelConfirm"));
        box.setDefaultButton(cont);
        box.exec();   // Esc 与标题栏关闭都落在 RejectRole 的「取消」上
        return box.clickedButton() == cont;
    }

    // 一次 H3D 导出的结果（成员函数在关闭进度窗口之后才输出——02 §3.8"失败时先关闭进度窗口"）
    struct H3dRunOutcome
    {
        H3dExportCode code = H3dExportCode::Unexpected;
        bool silent{ false };                       // 面板在泵事件期间已析构：不再输出
        bool resumePlayback{ false };               // 点击时动画在播（02 N-29 / 复审 V-5）：收尾恢复
        MIOFile::H3dExportRequest request;
        MIOFile::H3dExportPreflight preflight;
        MIOFile::H3dExportResult result;            // code == Ok 时有效
        H3dExportFailure failure;                   // code != Ok 时有效
    };

    // ST-1 ~ ST-10 的编排。面板在泵事件期间可能被析构：每次泵之后都经 self 校验，失效即
    // 以 silent 结束（适配层的检查点读到 false 会按取消收尾）。
    H3dRunOutcome h3dRunExport(PostWindow::mPostExportWordPanel* panel,
                               QPointer<PostWindow::mPostExportWordPanel>& self,
                               QPointer<H3dProgressDialog>& progress)
    {
        H3dRunOutcome outcome;
        MIOFile::H3dExportRequest& request = outcome.request;
        const auto finish = [&outcome](H3dExportCode code)
        {
            outcome.code = code;
            outcome.failure = h3dFailureOf(code);
            return outcome;
        };
        // N-11（02 v0.7 / 复审 V-3 第 9 点）：耗时自点击导出起算、至文件写出完成止，含预检
        // 与写出，扣除确认框等待
        QElapsedTimer runTimer;
        runTimer.start();
        qint64 confirmWaitMs = 0;
        QStringList emittedAnomalies;   // N-38 诊断去重（适配层按"变量 × 分量"去重后仍可能分批到达）
        const auto emitAnomalies = [&emittedAnomalies](const QStringList& list)
        {
            for (const QString& text : list)
                if (!emittedAnomalies.contains(text))
                {
                    emittedAnomalies.append(text);
                    h3dOutput(1, text);
                }
        };

        // ST-1：取当前后处理视口及其绑定的结果库（多视口 = 点击时激活的那个）
        mxr::REBUILD_PostRend* postRend = getCVM->getPostRenderWidget();
        const std::shared_ptr<postbridge::PostCorpusQuery> q =
            postRend != nullptr ? MIOFile::findPostCorpusQuery(postRend->getPostDataName()) : nullptr;
        if (postRend == nullptr || !q || !q->valid())
            return finish(H3dExportCode::NoResult);
        request.postName = postRend->getPostDataName();
        request.modelName = request.postName;   // 模型名 = 结果条目名（FR-13）

        // ST-2：点击时刻的快照。当前工况与云图开关取界面状态；云图登记选择（变量/分量/层/
        // 复部/数据位/坐标系）由适配层从结果库的登记读回
        const int currentFrame = postRend->getPostRender()->currentFrame();
        request.currentFrame = currentFrame;
        {
            const mPostGUIData* guiData = getCVM->getGUIDataByPostRender(postRend);
            request.includeCloud = guiData != nullptr && guiData->_cloudRenderApplied;
            request.useCornerData = guiData != nullptr && guiData->_useCornerData;
        }
        // ST-2 快照（播放态，02 v0.6 R12 / N-29 / 复审 V-5）：动画正在播放 → 记录并立即暂停。
        // 暂停必须早于任何事件泵（预检的泵、确认框的嵌套事件循环都会派发动画定时器），否则
        // 定时器会推进播放。入口用公有口，不改 mPost3DResult.*；旧"动画"面板在播时同样停
        //（两处驱动共用会话播放器，其单独覆盖是否必要由 S6 实测确认；hub 的转发口首次调用
        // 会懒建面板对象、不挂载、不可见）
        {
            const std::shared_ptr<PostWindow::mPost3DResultPanel> cloudPanel =
                PostWindow::mPostInfoHub::getInstance()->cloudResultPanel();
            if (cloudPanel != nullptr && cloudPanel->isRealtimeAnimPlaying())
            {
                outcome.resumePlayback = true;
                cloudPanel->stopRealtimeEngineIfActive();
            }
            PostWindow::mPostInfoHub::getInstance()->slot_PlayAnimation(false);
        }
        // 帧范围 = 当前工况的帧 ∩ 浮层动画有效帧域（同视频及既有界面规则：语料全帧域 →
        // 浮层域覆盖）。帧集合按既有工况分组算好交给适配层，适配层只校验（04 S-6）
        {
            const std::vector<int> ids = q->frames().ids();
            int first = 1;
            int last = 1;
            if (!ids.empty())
            {
                first = *std::min_element(ids.begin(), ids.end());
                last = *std::max_element(ids.begin(), ids.end());
            }
            const std::shared_ptr<PostWindow::mPost3DResultPanel> cloudPanel =
                PostWindow::mPostInfoHub::getInstance()->cloudResultPanel();
            request.frameDomainSpecified =
                cloudPanel != nullptr && cloudPanel->realtimeFrameIdDomain(first, last);
            request.frameDomainFirst = first;
            request.frameDomainLast = last;
            const auto groups = PostWindow::qCaseGroups(*q);
            for (const auto& group : groups)
            {
                const std::vector<int>& caseFrames = group.second;
                if (std::find(caseFrames.begin(), caseFrames.end(), currentFrame) == caseFrames.end())
                    continue;   // 不是当前工况
                request.caseFrameIds = caseFrames;
                for (int frame : caseFrames)
                    if (frame >= first && frame <= last)
                        request.frameIds.push_back(frame);
                break;
            }
        }

        // ST-3 / ST-4 / ST-6：预检（适配层）。进度窗口在首个 stage=0 检查点（元数据级检查
        // 全部通过之后、任何读文件动作之前）创建并显示——时间戳与拟定文件名此刻取定一次
        //（02 v0.7 §2.2 / 复审 V-3 第 7 点），show() 之后立即泵一次。窗口出现前没有任何
        // 泵点（元数据级检查瞬时完成，无需输入屏蔽），窗口出现后模态屏蔽主窗口
        MIOFile::H3dExportPreflight& preflight = outcome.preflight;
        QString stamp;   // 窗口出现时取定的时间戳，ST-7 沿用（02 v0.7 §2.2）
        {
            stamp = QDateTime::currentDateTime().toString("yyyy-MM-dd-HH-mm-ss");
            const QString plannedName = QStringLiteral("报告动画%1.h3d").arg(stamp);
            int preDone = -1;
            const MIOFile::H3dExportTick preflightTick =
                [&self, &progress, &panel, &plannedName, &preDone, &emitAnomalies](const MIOFile::H3dExportProgress& p)
            {
                if (progress.isNull() && !self.isNull() && panel != nullptr)
                {
                    // 首个 stage=0 检查点：创建并显示进度窗口（复审 V-3 第 1 点）
                    progress = new H3dProgressDialog(plannedName, panel->window());
                    progress->show();
                }
                if (p.stage == 0 && !progress.isNull())
                {
                    preDone = qMax(preDone, p.frameDone);
                    progress->setPreflightProgress(preDone, p.frameCount);
                }
                emitAnomalies(p.newAnomalies);   // 值源异常诊断（N-38）：发生时即时输出
                h3dPumpEvents();   // show() 后立即泵一次；此后每个检查点保持重绘、可取消
                return !self.isNull() && !progress.isNull() && !progress->isCancelRequested();
            };
            preflight = MIOFile::h3dExportPreflight(request, preflightTick);
        }
        emitAnomalies(preflight.sourceAnomalies);   // 兜底：检查点间隙发生的诊断也输出
        if (!self)
        {
            outcome.silent = true;
            return outcome;
        }
        if (preflight.code != H3dExportCode::Ok)
        {
            outcome.code = preflight.code;
            outcome.failure = preflight.failure;
            return outcome;
        }
        if (!progress.isNull())
        {
            progress->setScopeText(h3dScopeText(preflight));
            h3dPumpEvents();
        }

        // ST-6：结果库内有不支持单元 → 确认框，叠于进度窗口之上（复审 V-3 第 6 点：Qt 的
        // 模态屏蔽以最近进入模态的窗口为准，层叠可行；焦点与输入由 S6 冒烟确认）。可写单元
        // 为 0 时适配层已按 ST-6a 拒绝
        qint64 skippedTotal = 0;
        for (const MIOFile::H3dSkipTypeRow& row : preflight.skipped)
            skippedTotal += row.count;
        if (skippedTotal > 0)
        {
            QElapsedTimer confirmTimer;
            confirmTimer.start();
            const bool proceed = h3dConfirmSkip(progress.data(), preflight);
            confirmWaitMs += confirmTimer.elapsed();   // N-11：扣除确认框等待
            if (!proceed)
                return finish(H3dExportCode::Cancelled);   // ST-6b：不产生文件、不建目录、不占文件名
        }
        if (!self)
        {
            outcome.silent = true;
            return outcome;
        }

        // ST-7：工作目录（不存在则创建）与取名——报告动画<时间戳>.h3d，时间戳沿用窗口出现
        // 时取定的那一个（02 v0.7 §2.2）；同秒重名依次 _2、_3…，取第一个不存在的名字，不覆盖
        //（序号在真正写出前分配；预检期取消的那次不占文件名）
        const QString workingDir = MAppConfiguration::mAppConfiguration::getInstance()->_workingDir;
        if (!QDir().mkpath(workingDir))
        {
            H3dExportFailure failure = h3dFailureOf(H3dExportCode::DirCreateFailed);   // ST-7a
            failure.path = workingDir;
            outcome.code = failure.code;
            outcome.failure = failure;
            return outcome;
        }
        {
            QString name = QStringLiteral("报告动画%1.h3d").arg(stamp);
            for (int serial = 2; QFileInfo::exists(QDir(workingDir).filePath(name)); ++serial)
                name = QStringLiteral("报告动画%1_%2.h3d").arg(stamp).arg(serial);
            request.targetPath = QDir(workingDir).absoluteFilePath(name);
            // 同秒重名须追加序号时，窗口第 1 行、开始提示与完成提示均写实际文件名（02 v0.7 §2.2）
            if (!progress.isNull())
                progress->setFileName(QFileInfo(request.targetPath).fileName());
        }

        // ST-8：开始提示即时上屏——只派发重绘请求（UpdateRequest），不跑事件泵（不派发定时器
        // 与用户输入；04 S-8）。PostWindow 不依赖 MainWindow，取不到输出窗口控件，故走这条
        h3dOutput(0, MIOFile::h3dExportStartText(request, preflight));
        QCoreApplication::sendPostedEvents(nullptr, QEvent::UpdateRequest);

        // ST-9 / ST-10：取数与库写出。进度窗口自预检起已显示；适配层在每帧取数前与每个分量
        // 取数后各回调一次：推进进度（只增不减）、泵事件、读取消请求
        {
            int writeDone = -1;
            const MIOFile::H3dExportTick writeTick =
                [&self, &progress, &writeDone, &emitAnomalies](const MIOFile::H3dExportProgress& p)
            {
                if (p.stage == 1 && !progress.isNull())
                {
                    writeDone = qMax(writeDone, p.frameDone);
                    progress->setWriteProgress(writeDone, p.frameCount);
                }
                emitAnomalies(p.newAnomalies);
                h3dPumpEvents();
                return !self.isNull() && !progress.isNull() && !progress->isCancelRequested();
            };
            outcome.result = MIOFile::h3dExportWrite(request, preflight, writeTick);
        }
        emitAnomalies(outcome.result.sourceAnomalies);
        if (!self)
        {
            outcome.silent = true;
            return outcome;
        }
        // 成功出口先把进度置 100% 再关闭进度窗口（02 v0.7 / 复审 SB-4：末帧取数之后到达的
        // 取消请求按成功处理）；失败与取消不到 100%
        if (outcome.result.code == H3dExportCode::Ok && !progress.isNull())
            progress->setFinishing();
        // N-11：耗时自点击导出起算、至文件写出完成止，含预检与写出、扣除确认框等待
        if (outcome.result.code == H3dExportCode::Ok)
            outcome.result.elapsedMs = static_cast<double>(runTimer.elapsed() - confirmWaitMs);
        // 取消请求在目标文件原子替换之后到达 = 导出已成功（02 §3.8），按成功报告
        outcome.code = outcome.result.code;
        outcome.failure = outcome.result.failure;
        return outcome;
    }

    // ST-11 结果提示（进度窗口已关闭）
    void h3dReport(const H3dRunOutcome& outcome, PostWindow::mPostExportWordPanel* panel)
    {
        if (outcome.silent)
            return;
        if (outcome.code != H3dExportCode::Ok)
        {
            h3dOutput(h3dLevelOf(outcome.code), MIOFile::h3dExportFailureText(outcome.failure));
        }
        else
        {
            // 成功：完成 → 详情 → 提示类（每类最多一条）
            h3dOutput(0, QStringLiteral("H3D 导出完成: ") + outcome.request.targetPath);
            h3dOutput(0, MIOFile::h3dExportDetailText(outcome.result));
            const QStringList hints = MIOFile::h3dExportHintTexts(outcome.result);
            for (const QString& hint : hints)
                h3dOutput(1, hint);
        }
        if (outcome.code == H3dExportCode::Cancelled)
        {
            // 焦点回到"导出动画"按钮
            if (QPushButton* button = panel->findChild<QPushButton*>(QStringLiteral("pushButton_exportVideo")))
                button->setFocus(Qt::OtherFocusReason);
        }
    }
}

namespace PostWindow
{
    namespace
    {
        // 帧上屏探针（2026-11-20 逐帧截取用）：监视渲染控件 Paint 事件。OSG 帧
        // 绘制在 Paint 组合完成——seek 后的首次 Paint 即新帧已上屏，比"单拍延迟
        // 定时器"贴实渲染节拍（控件常驻刷新定时器下 Paint 频发，每次都是当期
        // FBO 内容的组合）
        class FramePaintProbe : public QObject
        {
        public:
            std::function<void()> onPaint;
            bool eventFilter(QObject* watched, QEvent* event) override
            {
                if (event->type() == QEvent::Paint && onPaint)
                    onPaint();
                return QObject::eventFilter(watched, event);
            }
        };

        // 参数化（线性/模态）导出会话推进节拍（tick 速率，非视频帧率——视频帧率仍取
        // 入口 fps 交 ffmpeg -framerate）。2 tick/s=500ms/档：单档截帧最坏约 200ms
        //（探针 150 兜底+settle 16+截屏）≪ 500ms，事件串行无堆积；20 档约 10s ≪
        // 30s 看门狗（R-05 对策：会话 setFrameRate 播放中即时生效，是现成旋钮）
        constexpr int kParamCaptureTickFps = 2;

        // 值预装载+渐进装载等待（帧域/参数化两分支共用；语句自
        // exportAnimationFrames 原段逐字搬移——失败文案段内直出，消息时机与渠道
        // 与现状一致）。返回 false=已向用户提示并取消。
        static bool preloadAndAwaitFrameData(mxr::REBUILD_PostRend* postRend,
            std::shared_ptr<mPost3DResultPanel> cloudPanel, int fNo, int sNo)
        {
            //GUI 侧逐帧预装载值数据：渲染层不读 mxdb 文件，未切过帧的值只在切帧链里
            //readCloudData 入语料——录制前按当前变量身份对范围补读（-1=面板上下文不
            //就绪，跳过预读走原就绪检查口径）；失败帧录出来是空值/陈旧画面，直接取消。
            //诊断串随读数一并输出（读/跳/失败计数+语料登记核验——素模排障面）
            if (cloudPanel != nullptr)
            {
                // 值预装载静默执行（免逐帧切换重读文件）；仅失败/跳过时提示
                QString preloadDiag;
                const int failed = cloudPanel->preloadFrameValues(fNo, sNo, &preloadDiag);
                if (failed < 0)
                {
                    MxFunctions::mGlobalSignals::getInstance()->outputMessageSig(1, QString("帧值预装载跳过：%1").arg(preloadDiag), true);
                }
                else if (failed > 0)
                {
                    // 失败/跳过场景带排障诊断串（读/跳/登记核验计数），成功静默
                    MxFunctions::mGlobalSignals::getInstance()->outputMessageSig(2, QString("帧值预读失败（%1 帧），已取消导出：%2").arg(failed).arg(preloadDiag), true);
                    return false;
                }
            }
            // 渐进装载静默等待（帧表分片构建，超时上限 15 秒；免手动二次点击）
            postRend->getPostRender()->requestFrames(fNo, sNo);
            {
                QElapsedTimer loadWait;
                loadWait.start();
                int notReadyFrame = firstNotReadyFrame(postRend, fNo, sNo);
                while (notReadyFrame > 0 && loadWait.elapsed() < 15000)
                {
                    QCoreApplication::processEvents(QEventLoop::AllEvents, 50);
                    notReadyFrame = firstNotReadyFrame(postRend, fNo, sNo);
                }
                if (notReadyFrame > 0)
                {
                    MxFunctions::mGlobalSignals::getInstance()->outputMessageSig(2, QString("帧 %1 数据装载超时，请稍后重试录制").arg(notReadyFrame), true);
                    return false;
                }
            }
            return true;
        }

    }

    mPostExportWordPanel::mPostExportWordPanel(QWidget* parent) : mPanelBase(parent)
    {
        setupUI();

        // 与云图面板统一：折叠区注册到基类统一管理
        m_foldWidgets.append(_contentFold);
        m_foldWidgets.append(_titleFold);
        m_foldWidgets.append(_executeFold);

        //截图窗口
        _pictureDialog = new mReportPictureDialog(this);

        //初始化界面：只清空列表，不删除图片目录，避免多节点图片互相清除
        clearListWidget(_listWidget);

        //连接信号与槽
        connect(_listWidget, SIGNAL(itemClicked(QListWidgetItem*)), this, SLOT(slot_clickContentList(QListWidgetItem*)));
        connect(_checkBox_text, SIGNAL(toggled(bool)), this, SLOT(slot_textCheckBox(bool)));
        connect(_textEdit, SIGNAL(textChanged()), this, SLOT(slot_textChanged()));
        connect(_checkBox_screenshot, SIGNAL(toggled(bool)), this, SLOT(slot_pictureCheckBox(bool)));
        connect(_pushButton_saveView, SIGNAL(clicked()), this, SLOT(slot_savePictureButton()));
        connect(_pushButton_editScreenshot, SIGNAL(clicked()), this, SLOT(slot_editPictureButton()));
        connect(_checkBox_subheader, SIGNAL(toggled(bool)), this, SLOT(slot_titleCheckBox(bool)));
        connect(_checkBox_user, SIGNAL(toggled(bool)), this, SLOT(slot_personCheckBox(bool)));
        connect(_checkBox_company, SIGNAL(toggled(bool)), this, SLOT(slot_companyCheckBox(bool)));
        connect(_checkBox_addresa, SIGNAL(toggled(bool)), this, SLOT(slot_addressCheckBox(bool)));
        connect(_checkBox_phone, SIGNAL(toggled(bool)), this, SLOT(slot_phoneCheckBox(bool)));
        connect(_lineEdit_subHeader, SIGNAL(textChanged(QString)), this, SLOT(slot_titleTextChanged()));
        connect(_lineEdit_user, SIGNAL(textChanged(QString)), this, SLOT(slot_userTextChanged()));
        connect(_lineEdit_company, SIGNAL(textChanged(QString)), this, SLOT(slot_companyTextChanged()));
        connect(_lineEdit_address, SIGNAL(textChanged(QString)), this, SLOT(slot_addressTextChanged()));
        connect(_lineEdit_phone, SIGNAL(textChanged(QString)), this, SLOT(slot_phoneTextChanged()));
        connect(_pushButton_generator, SIGNAL(clicked()), this, SLOT(slot_generateButton()));
        connect(_pushButton_open, SIGNAL(clicked()), this, SLOT(slot_autoOpen()));
        connect(_comboBox_format, SIGNAL(currentIndexChanged(int)), this, SLOT(slot_formatChanged(int)));
        connect(_pushButton_exportVideo, SIGNAL(clicked()), this, SLOT(slot_exportAnimation()));

        //初始化导出格式
        initFormatComboBox();

        //切换界面语言
        connect(MxFunctions::mGlobalSignals::getInstance(), SIGNAL(updateTranslator(int)), this, SLOT(slot_changeLanguage(int)));
        slot_changeLanguage(MAppConfiguration::mAppConfiguration::getInstance()->_language);

        //（原 setMinimumWidth(300) 已删，2026-11-27 窄栏裁切排查：与"Info dock 最小宽 280"矛盾，下限回归内容最小宽）

        _grabInited = false;
    }

    mPostExportWordPanel::~mPostExportWordPanel()
    {
    }

    /*
    * 构建面板控件（结构由原 UI/UI_PostExportWord.h 内联）：
    * 折叠组"报告内容"（内容列表/文本/截图/图像格式/动画格式+导出动画）
    * + "标题信息"（副标题/分析员/公司/地址/电话）+ "执行"（导出格式/自动打开/生成）。
    */
    void mPostExportWordPanel::setupUI()
    {
        _mainLayout = new QVBoxLayout(this);
        _mainLayout->setContentsMargins(2, 0, 2, 0);

        /********************视图********************/
        _contentFold = new FoldSection("报告内容", this);

        // 视图名称列表
        _listWidget = new QListWidget(this);
        _listWidget->setObjectName(QString::fromUtf8("listWidget"));
        _listWidget->setContextMenuPolicy(Qt::NoContextMenu);
        _listWidget->setDragDropMode(QAbstractItemView::DragOnly);
        _listWidget->setMaximumHeight(160);      // 设置最大高度
        _listWidget->setMinimumHeight(160);      // 设置最小高度
        _contentFold->addRow(_listWidget);
        _listWidget->show();

        _checkBox_text = new QCheckBox(this);
        _checkBox_text->setObjectName(QString::fromUtf8("checkBox_text"));
        _checkBox_text->setChecked(false);
        _checkBox_text->setText("文本");
        _contentFold->addRow(_checkBox_text);
        _checkBox_text->show();

        // 文本
        _textEdit = new QTextEdit(this);
        _textEdit->setObjectName(QString::fromUtf8("textEdit"));
        _textEdit->setEnabled(false);
        _contentFold->addRow(_textEdit);
        _textEdit->show();

        // 截图
        _checkBox_screenshot = new QCheckBox(this);
        _checkBox_screenshot->setObjectName(QString::fromUtf8("checkBox_screenshot"));
        _checkBox_screenshot->setChecked(false);
        _checkBox_screenshot->setText("截图");
        _pushButton_saveView = new QPushButton(this);
        _pushButton_saveView->setObjectName(QString::fromUtf8("pushButton_saveView"));
        _pushButton_saveView->setEnabled(false);
        _pushButton_saveView->setMinimumSize(QSize(80, 0));
        _pushButton_saveView->setText("保存当前视图");
        _pushButton_editScreenshot = new QPushButton(this);
        _pushButton_editScreenshot->setObjectName(QString::fromUtf8("pushButton_editScreenshot"));
        _pushButton_editScreenshot->setEnabled(false);
        _pushButton_editScreenshot->setMinimumSize(QSize(80, 0));
        _pushButton_editScreenshot->setText("编辑截图");
        _contentFold->addRow(_checkBox_screenshot, _pushButton_saveView, _pushButton_editScreenshot);
        _checkBox_screenshot->show();
        _pushButton_saveView->show();
        _pushButton_editScreenshot->show();

        // 图像格式
        _comboBox_imageFormat = new QComboBox(this);
        _comboBox_imageFormat->setObjectName(QString::fromUtf8("comboBox_imageFormat"));
        QStringList imageFormats;
        imageFormats << "PNG" << "JPEG" << "BMP" << "TIFF";
        _comboBox_imageFormat->addItems(imageFormats);
        _contentFold->addRow(_comboBox_imageFormat);
        _comboBox_imageFormat->show();

        // 动画输出格式 + 导出动画
        _comboBox_videoFormat = new QComboBox(this);
        _comboBox_videoFormat->setObjectName(QString::fromUtf8("comboBox_videoFormat"));
        QStringList videoFormats;
        videoFormats << "AVI" << "GIF" << "MPEG" << "MP4" << "H3D";
        _comboBox_videoFormat->addItems(videoFormats);
        _pushButton_exportVideo = new QPushButton(this);
        _pushButton_exportVideo->setObjectName(QString::fromUtf8("pushButton_exportVideo"));
        _pushButton_exportVideo->setMinimumSize(QSize(80, 0));
        _pushButton_exportVideo->setText("导出动画");
        _contentFold->addRow(_comboBox_videoFormat, _pushButton_exportVideo);
        _comboBox_videoFormat->show();
        _pushButton_exportVideo->show();

        _contentFold->refreshLayout();
        _mainLayout->addWidget(_contentFold);

        /********************标题********************/
        _titleFold = new FoldSection("标题信息", this);

        // 副标题
        _checkBox_subheader = new QCheckBox(this);
        _checkBox_subheader->setObjectName(QString::fromUtf8("checkBox_subheader"));
        _checkBox_subheader->setChecked(false);
        _checkBox_subheader->setText("副标题");
        _lineEdit_subHeader = new QLineEdit(this);
        _lineEdit_subHeader->setObjectName(QString::fromUtf8("lineEdit_subHeader"));
        _lineEdit_subHeader->setEnabled(false);
        _titleFold->addRow(_checkBox_subheader, _lineEdit_subHeader);
        _checkBox_subheader->show();
        _lineEdit_subHeader->show();

        // 分析员
        _checkBox_user = new QCheckBox(this);
        _checkBox_user->setObjectName(QString::fromUtf8("checkBox_user"));
        _checkBox_user->setChecked(false);
        _checkBox_user->setText("分析员");
        _lineEdit_user = new QLineEdit(this);
        _lineEdit_user->setObjectName(QString::fromUtf8("lineEdit_user"));
        _lineEdit_user->setEnabled(false);
        _titleFold->addRow(_checkBox_user, _lineEdit_user);
        _checkBox_user->show();
        _lineEdit_user->show();

        // 公司
        _checkBox_company = new QCheckBox(this);
        _checkBox_company->setObjectName(QString::fromUtf8("checkBox_company"));
        _checkBox_company->setChecked(false);
        _checkBox_company->setText("公司");
        _lineEdit_company = new QLineEdit(this);
        _lineEdit_company->setObjectName(QString::fromUtf8("lineEdit_company"));
        _lineEdit_company->setEnabled(false);
        _titleFold->addRow(_checkBox_company, _lineEdit_company);
        _checkBox_company->show();
        _lineEdit_company->show();

        // 地址
        _checkBox_addresa = new QCheckBox(this);
        _checkBox_addresa->setObjectName(QString::fromUtf8("checkBox_addresa"));
        _checkBox_addresa->setChecked(false);
        _checkBox_addresa->setText("地址");
        _lineEdit_address = new QLineEdit(this);
        _lineEdit_address->setObjectName(QString::fromUtf8("lineEdit_address"));
        _lineEdit_address->setEnabled(false);
        _titleFold->addRow(_checkBox_addresa, _lineEdit_address);
        _checkBox_addresa->show();
        _lineEdit_address->show();

        // 电话
        _checkBox_phone = new QCheckBox(this);
        _checkBox_phone->setObjectName(QString::fromUtf8("checkBox_phone"));
        _checkBox_phone->setChecked(false);
        _checkBox_phone->setText("电话");
        _lineEdit_phone = new QLineEdit(this);
        _lineEdit_phone->setObjectName(QString::fromUtf8("lineEdit_phone"));
        _lineEdit_phone->setEnabled(false);
        _titleFold->addRow(_checkBox_phone, _lineEdit_phone);
        _checkBox_phone->show();
        _lineEdit_phone->show();

        _titleFold->refreshLayout();
        _mainLayout->addWidget(_titleFold);

        /********************执行********************/
        _executeFold = new FoldSection("执行", this);

        _comboBox_format = new QComboBox(this);
        _comboBox_format->setObjectName(QString::fromUtf8("comboBox_format"));
        _comboBox_format->setMinimumSize(QSize(100, 0));
        _executeFold->addRow(_comboBox_format);

        _pushButton_open = new QCheckBox(this);
        _pushButton_open->setObjectName(QString::fromUtf8("pushButton_open"));
        _pushButton_open->setMinimumSize(QSize(80, 0));
        _pushButton_open->setText("自动打开");

        _pushButton_generator = new QPushButton(this);
        _pushButton_generator->setObjectName(QString::fromUtf8("pushButton_generator"));
        _pushButton_generator->setMinimumSize(QSize(80, 0));
        _pushButton_generator->setCheckable(false);
        _pushButton_generator->setText("生成");
        _executeFold->addRow(_pushButton_open, _pushButton_generator);

        _executeFold->refreshLayout();
        _mainLayout->addWidget(_executeFold);

        /********************结束********************/
        _mainLayout->addStretch();
    }

    void mPostExportWordPanel::editExportWordForViewport(int caseid)
    {
        //视口绑定打开（用户定案 2026-11-04）：报告不按次生成实例——数据键=当前激活
        //后处理视口名：同视口重复打开沿用既有配置，切换视口后打开自动跟随新视口。
        //条目登记按视口名幂等（ExportWordData 挂在条目上，无条目则 addExportWordData
        //静默无效，故首开该视口时登记并初始化数据）
        auto* curPriv = VMManager->getCurrentViewportPrivate();
        if (curPriv == nullptr || curPriv->getViewportType() != MxFunctions::ViewportPost3D)
        {
            return;
        }
        const QString viewName = curPriv->getViewportName();
        if (viewName.isEmpty())
        {
            return;
        }

        _curViewName = viewName;

        auto& mgr = getCVM->getModelData()->getManager<mPostDataManager>(Physical_Post);
        if (!mgr.hasItemByViewName(PostData::ExportWordItem, viewName))
        {
            int exportWordId = mgr.getItemId(PostData::ExportWordItem);
            PostData::ExportWordInfo info;
            info.caseId = caseid;
            info._ExportWordId = exportWordId;
            info.itemName = QString("报告_%1").arg(exportWordId);
            info.viewName = viewName;
            mgr.addItem(PostData::ExportWordItem, info);

            updateExportWordPanel(caseid);
        }

        updateExportWordGUI();

        QWidget* subwin = getCVM->activatePostViewport();
        if (subwin)
        {
            if (!_grabInited) {
                // 预热改为离屏抓取：QWidget::grab() 强制视口完成一次 OpenGL 渲染合成，
                // 使帧缓冲/DWM 后备存储有内容，避免后续屏拷截图首图发黑；
                // 不触碰屏幕、不调用 winId()（winId 会强制窗口本地化，导致界面闪黑）
                subwin->grab();
                _grabInited = true;
            }
        }
    }

    void mPostExportWordPanel::updateExportWordGUI()
    {
        PostData::mPostExportWordData* curveData = getExportWordData();
        if (curveData == nullptr)
            return;

        blockAllSignals(true);

        // 先重置右侧编辑器
        _checkBox_text->setChecked(false);
        _textEdit->clear();
        _textEdit->setEnabled(false);
        _checkBox_screenshot->setChecked(false);
        _pushButton_saveView->setEnabled(false);
        _pushButton_editScreenshot->setEnabled(false);
        _pictureDialog->updatePictureList(QStringList());

        //设置标题信息窗口状态
        _checkBox_subheader->setChecked(curveData->_reportShowSubTitle);
        _checkBox_user->setChecked(curveData->_reportShowUser);
        _checkBox_company->setChecked(curveData->_reportShowCompany);
        _checkBox_addresa->setChecked(curveData->_reportShowAddress);
        _checkBox_phone->setChecked(curveData->_reportShowPhone);

        _lineEdit_subHeader->setText(curveData->_reportSubTitle);
        _lineEdit_user->setText(curveData->_reportUser);
        _lineEdit_company->setText(curveData->_reportCompany);
        _lineEdit_address->setText(curveData->_reportAddress);
        _lineEdit_phone->setText(curveData->_reportPhone);

        _listWidget->clear();

        // 记录当前应选中的类型：优先恢复上一次保存的类型，否则默认第一个
        QString targetType = _currentContentType;
        QListWidgetItem* targetItem = nullptr;
        int row = 0;
        for (auto& content : curveData->_reportContent)
        {
            if (content.bShowInList)
            {
                QString _typeStr = MAppConfiguration::mAppConfiguration::getInstance()->_language == 0 ? content.typeStr : content.typeStrEn;
                QListWidgetItem* item = new QListWidgetItem(_typeStr);
                item->setCheckState(content.bSelected ? Qt::Checked : Qt::Unchecked);
                _listWidget->addItem(item);

                if (targetType.isEmpty() || _typeStr == targetType)
                {
                    targetItem = item;
                    targetType = _typeStr;
                }
                ++row;
            }
        }

        if (targetItem)
        {
            _listWidget->setCurrentItem(targetItem);
            setCurrentContentType(targetType);
            refreshEditorByData(targetType);
        }
        else
        {
            setCurrentContentType(QString());
            _pictureDialog->setImageDir(getExportWordImageDir());
            _pictureDialog->updatePictureList(QStringList());
        }

        blockAllSignals(false);
    }

    void mPostExportWordPanel::updateExportWordPanel(int caseid)
    {
        QPointer<PostData::mPostExportWordData> curveData = new PostData::mPostExportWordData();
        if (!curveData)
            return;

        getCVM->getModelData()->getManager<mPostDataManager>(Physical_Post).addExportWordData(_curViewName, curveData);

        QStringList contents;
        QStringList contents_en;
        //if (MAppConfiguration::mAppConfiguration::getInstance()->_language == 0)
        {
            contents = QStringList{ QString("说明"),QString("模型"),QString("材料"),QString("截面属性"),
                                QString("分析工况"),QString("载荷"),QString("边界"),QString("连接"),
                                QString("接触"),QString("结果") };
        }
        //if (MAppConfiguration::mAppConfiguration::getInstance()->_language == 1)
        {
            contents_en = QStringList{ QString("Specification"),QString("Model"),QString("Materials"),QString("Property"),
                    QString("Case"),QString("Load"),QString("Boundary"),QString("Connect"),QString("Contact"),QString("Result") };
        }

        curveData->_reportContent.clear();
        int contentCnt = contents.size();
        for (int inx = 0; inx < contentCnt; inx ++) {
            Type_WordContent _listcontent;
            _listcontent.typeStr = contents[inx];
            _listcontent.typeStrEn = contents_en[inx];
            _listcontent.bShowInList = true;
            _listcontent.bSelected = true;
            _listcontent.ContentChecked = false;
            _listcontent.pictureChecked = false;

            curveData->_reportContent.push_back(_listcontent);
        }

        curveData->_reportShowSubTitle = false;
        curveData->_reportShowUser = false;
        curveData->_reportShowCompany = false;
        curveData->_reportShowAddress = false;
        curveData->_reportShowPhone = false;
    }

    void mPostExportWordPanel::initReportPanel()
    {
        // 仅清空列表内容，不再删除图片目录。
        // 截图按 _curViewName 子目录隔离，避免多节点互相删除。
        clearListWidget(_listWidget);
    }

    PostData::mPostExportWordData* mPostExportWordPanel::getExportWordData() const
    {
        if (_curViewName.isEmpty())
            return nullptr;
        return getCVM->getModelData()->getManager<mPostDataManager>(Physical_Post).getExportWordData(_curViewName);
    }

    QString mPostExportWordPanel::getExportWordImageDir() const
    {
        QString exePath = QCoreApplication::applicationDirPath();
        QString baseDir = exePath + "/Report/post-images";
        if (_curViewName.isEmpty())
            return baseDir;
        return baseDir + "/" + _curViewName;
    }

    PostData::Type_WordContent* mPostExportWordPanel::findWordContent(PostData::mPostExportWordData* data, const QString& type) const
    {
        if (data == nullptr || type.isEmpty())
            return nullptr;
        for (auto& content : data->_reportContent)
        {
            if (content.typeStr == type || content.typeStrEn == type)
                return const_cast<PostData::Type_WordContent*>(&content);
        }
        return nullptr;
    }

    void mPostExportWordPanel::blockAllSignals(bool block)
    {
        _listWidget->blockSignals(block);
        _checkBox_text->blockSignals(block);
        _textEdit->blockSignals(block);
        _checkBox_screenshot->blockSignals(block);
        _pushButton_saveView->blockSignals(block);
        _pushButton_editScreenshot->blockSignals(block);
        _checkBox_subheader->blockSignals(block);
        _checkBox_user->blockSignals(block);
        _checkBox_company->blockSignals(block);
        _checkBox_addresa->blockSignals(block);
        _checkBox_phone->blockSignals(block);
        _lineEdit_subHeader->blockSignals(block);
        _lineEdit_user->blockSignals(block);
        _lineEdit_company->blockSignals(block);
        _lineEdit_address->blockSignals(block);
        _lineEdit_phone->blockSignals(block);
    }

    QString mPostExportWordPanel::currentContentType() const
    {
        return _currentContentType;
    }

    void mPostExportWordPanel::setCurrentContentType(const QString& type)
    {
        _currentContentType = type;
    }

    void mPostExportWordPanel::refreshEditorByData(const QString& contentType)
    {
        PostData::mPostExportWordData* curveData = getExportWordData();
        if (curveData == nullptr)
            return;

        PostData::Type_WordContent* content = findWordContent(curveData, contentType);
        if (content == nullptr)
            return;

        _checkBox_text->setChecked(content->ContentChecked);
        _textEdit->setEnabled(content->ContentChecked);
        if (content->ContentChecked)
            _textEdit->setText(content->ContentStr);
        else
            _textEdit->clear();

        _checkBox_screenshot->setChecked(content->pictureChecked);
        _pushButton_saveView->setEnabled(content->pictureChecked);
        _pushButton_editScreenshot->setEnabled(content->pictureChecked);

        _pictureDialog->setImageDir(getExportWordImageDir());
        _pictureDialog->updatePictureList(content->pictureList);
    }

    void mPostExportWordPanel::clearAllContainer()
    {
        html_.clear();
        piclistModel_.clear();
        piclistMaterial_.clear();
        piclistProperty_.clear();
        piclistCase_.clear();
        piclistLoad_.clear();
        piclistBoundary_.clear();
        listPartInfo_.clear();
        listMaterialInfo_.clear();
        listPropertyInfo_.clear();
        listCaseInfo_.clear();
        listLoadInfo_.clear();
        listBoundaryInfo_.clear();
        piclistResult_.clear();

        _modelPics.clear();
        _materialPics.clear();
        _propertyPics.clear();
        _casePics.clear();
        _loadPics.clear();
        _boundaryPics.clear();
        _connectPics.clear();
        _contactPics.clear();
        _resultPics.clear();
    }

    void mPostExportWordPanel::copyPictureFolder(QString src, QString dst)
    {
        QDir source(src);
        QDir destination(dst);

        if (destination.exists())
        {
            destination.removeRecursively();
            destination.mkdir(dst);
        }
        else
            destination.mkdir(dst);

        // 遍历源目录中的所有条目  
        QFileInfoList entries = source.entryInfoList(QDir::NoDotAndDotDot | QDir::AllDirs | QDir::Files);
        for (const QFileInfo& entry : entries) {
            QString srcPath = entry.absoluteFilePath();
            QString dstPath = destination.absoluteFilePath(entry.fileName());

            if (entry.isDir())
            {
                // 如果是目录，则递归调用copyDir  
                copyPictureFolder(srcPath, dstPath);
            }
            else
            {
                // 如果是文件，则拷贝文件  
                QFile srcFile(srcPath);
                QFile dstFile(dstPath);
                srcFile.copy(dstPath);
            }
        }
    }

    void mPostExportWordPanel::getCurrentTime()
    {
        QDateTime currentDateTime = QDateTime::currentDateTime();
        testDate_ = currentDateTime.toString("yyyy-MM-dd hh:mm:ss");
    }

    QString mPostExportWordPanel::getmxFileName(QString dir)
    {
        QDir exePath(dir);
        QStringList mxFileNames;
        if (exePath.exists())
        {
            //获取文件夹中的所有文件
            QFileInfoList files = exePath.entryInfoList(QDir::Files);
            //遍历文件列表，筛选出txt文件
            for (const QFileInfo& fileinfo : files)
            {
                if (fileinfo.suffix() == "txt")
                {
                    mxFileNames.append(fileinfo.fileName());
                }
            }
        }
        if (mxFileNames.size() != 0)
        {
            return mxFileNames[0];
        }
        return QString();
    }

    void mPostExportWordPanel::getModelImageFiles(QDir reportDir)
    {
        QStringList filter;
        filter << "*.png";
        QString exePath = QCoreApplication::applicationDirPath();
        reportDir.setNameFilters(filter);
        QFileInfoList files = reportDir.entryInfoList(QDir::Files);
        QString dir = "images/";
        for (const QFileInfo& fileinfo : files)
        {
            QString file = fileinfo.fileName();
            if (file.startsWith("model_"))
            {
                //piclistModel_.append(dir + file);
                _modelPics.append(fileinfo.absoluteFilePath());
            }
            else if (file.startsWith("material_"))
            {
                //piclistMaterial_.append(dir + file);
                _materialPics.append(fileinfo.absoluteFilePath());
            }
            else if (file.startsWith("property_"))
            {
                //piclistProperty_.append(dir + file);
                _propertyPics.append(fileinfo.absoluteFilePath());
            }
            else if (file.startsWith("case_"))
            {
                //piclistCase_.append(dir + file);
                _casePics.append(fileinfo.absoluteFilePath());
            }
            else if (file.startsWith("load_"))
            {
                //piclistLoad_.append(dir + file);
                _loadPics.append(fileinfo.absoluteFilePath());
            }
            else if (file.startsWith("boundary_"))
            {
                //piclistBoundary_.append(dir + file);
                _boundaryPics.append(fileinfo.absoluteFilePath());
            }
            else if (file.startsWith("connect_"))
            {
                //piclistBoundary_.append(dir + file);
                _connectPics.append(fileinfo.absoluteFilePath());
            }
            else if (file.startsWith("contact_"))
            {
                //piclistBoundary_.append(dir + file);
                _contactPics.append(fileinfo.absoluteFilePath());
            }
            else if (file.startsWith("postResult_"))
            {
                //piclistResult_.append(dir + file);
                _resultPics.append(fileinfo.absoluteFilePath());
            }
        }
    }

    //void mPostExportWordPanel::getModelDescription(QString dir)
    //{
    //    ModelData::mModelData* _modelData = getCVM->getModelData();
    //    // 整理部件数据  listPartInfo_
    //    QHash<int, mPartData*>& partList = _modelData->getMeshData()->GetAllParts();
    //    int PartCount = partList.size();
    //    QHash<int, mPartData*>::const_iterator partIter;
    //    for (partIter = partList.constBegin(); partIter != partList.constEnd(); partIter++) {
    //        PartInfo part;
    //        // 获取部件ID和名称
    //        int partId = partIter.key();
    //        mPartData* _partData = partIter.value();
    //        QString partName = _partData->getPartName();
    //        // 写ID和名称
    //        part.paraNames.append("部件名");
    //        part.paraContents.append(partName);

    //        if (1)
    //        {
    //            // 获取截面属性ID
    //            int sectionID = _modelData->getMapRelationManager().getMapRelation<int>({ Physical_Part, partId }, Physical_Property);
    //            mPropertyBase* sectionBase = _modelData->getManager<mPropertyManager>(Physical_Property).getPropertyData(sectionID);
    //            if (sectionBase) {
    //                // 写部件截面属性
    //                part.paraNames.push_back("属性名");
    //                part.paraContents.append(sectionBase->getPropertyName());

    //                int matID = _modelData->getMapRelationManager().getMapRelation<int>({ Physical_Property, sectionID }, Physical_Material);
    //                std::shared_ptr<mMaterialBase> _materialBase = _modelData->getManager<mMaterialManager>(Physical_Material).getMaterialData(matID);
    //                if (_materialBase) {
    //                    //写部件材料名
    //                    part.paraNames.push_back("材料名");
    //                    part.paraContents.append(_materialBase->getMaterialName());

    //                    // 写部件材料类型
    //                    part.paraNames.push_back("材料类型");
    //                    part.paraContents.append(_materialBase->getMaterialTypeStr());
    //                }
    //                else {
    //                    mGlobalSignals::getInstance()->outputMessageSig(QString("部件“%1”没有材料属性数据，无法输出材料名及材料类型!").arg(partName));
    //                }
    //            }
    //            else {
    //                mGlobalSignals::getInstance()->outputMessageSig(QString("部件“%1”没有截面属性数据，无法输出截面属性及材料属性!").arg(partName));
    //            }
    //        }
    //        else {
    //            mGlobalSignals::getInstance()->outputMessageSig(QString("部件“%1”没有部件属性数据，无法输出截面属性及材料属性!").arg(partName));
    //        }

    //        // 写部件节点数
    //        part.paraNames.push_back("节点数");
    //        part.paraContents.append(MxFunctions::mNumberToString(_partData->getTotalNodeNum()));

    //        // 写部件单元数
    //        part.paraNames.push_back("单元数");
    //        part.paraContents.append(MxFunctions::mNumberToString(_partData->getTotalElementNum()));

    //        listPartInfo_.append(part);
    //    }
    //    
    //    // 整理材质数据   listMaterialInfo_
    //    std::map<int, std::shared_ptr<mMaterialBase>>& _allMaterials = _modelData->getManager<mMaterialManager>(Physical_Material).GetAllMaterials();
    //    int materialNum = _allMaterials.size();
    //    for (auto& id2Material : _allMaterials) {
    //        PartInfo material;
    //        std::shared_ptr<mMaterialBase> tepmat = id2Material.second;
    //        if (tepmat != nullptr)
    //        {
    //            //材料名
    //            material.paraNames.push_back("材料");
    //            material.paraContents.push_back(tepmat->getMaterialName());

    //            //材料类型
    //            QString mattype = tepmat->getMaterialTypeStr();
    //            material.paraNames.push_back("材料类型");
    //            material.paraContents.push_back(mattype);

    //            //其他参数
    //            QHash<MxFunctions::MaterialType, QHash<MxFunctions::MaterialPropType, QVariant>>& matProp = tepmat->getAllProps();
    //            QHash<MxFunctions::MaterialPropType, QVariant> props = matProp.value(tepmat->getMaterialType());

    //            QHash<MxFunctions::MaterialPropType, QVariant>::const_iterator propIter;
    //            for (propIter = props.constBegin(); propIter != props.constEnd(); propIter++) {
    //                material.paraNames.push_back(MxFunctions::mOtherFunction::getMaterialPropStr(propIter.key()));
    //                const QVariant& _value = propIter.value();
    //                // if (_value.canConvert<QString>())
    //                if (_value.isValid()) {
    //                    switch (_value.type()) {
    //                    case QMetaType::Int:
    //                    {
    //                        material.paraContents.push_back(MxFunctions::mNumberToString((_value.toInt())));
    //                        break;
    //                    }
    //                    case QMetaType::QString:
    //                    {
    //                        material.paraContents.push_back(_value.toString());
    //                        break;
    //                    }
    //                    case QMetaType::Double:
    //                    {
    //                        material.paraContents.push_back(MxFunctions::mNumberToString((_value.toDouble())));
    //                        break;
    //                    }
    //                    default:
    //                    {
    //                        material.paraContents.push_back("");
    //                        mGlobalSignals::getInstance()->outputMessageSig(QString("未处理的材质属性数据类型（“%1”）!").arg(_value.type()));
    //                        break;
    //                    }
    //                    }
    //                }
    //                else {
    //                    material.paraContents.push_back("");
    //                }
    //            }
    //        }

    //        listMaterialInfo_.append(material);
    //    }

    //    // 整理属性数据  listPropertyInfo_
    //     std::vector<int> propIds = _modelData->getAllPhyID(Physical_Property);  //getManager<mPropertyManager>(Physical_Property).getPropertyData(sectionID);
    //     for (auto id : propIds) {
    //         mPropertyBase* sectionBase = _modelData->getManager<mPropertyManager>(Physical_Property).getPropertyData(id);
    //         if (sectionBase) {
    //             PartInfo property;
    //             //截面属性名
    //             property.paraNames.push_back("截面属性名");
    //             property.paraContents.push_back(sectionBase->getPropertyName());

    //             //类型
    //             property.paraNames.push_back("类型");
    //             property.paraContents.push_back(sectionBase->getPropertyTypeStr());

    //             // todo: 没有getParameterList函数统计属性，没法统计其他参数
    //             mDataList datalist;
    //             //其他参数
    //             sectionBase->getParameterList(datalist);

    //             //填充输出数据
    //             const int othercount = datalist.getDataCount();
    //             for (int j = 0; j < othercount; ++j)
    //             {
    //                 mBaseData* tepData = datalist.getData(j);
    //                 if (tepData == nullptr)
    //                 {
    //                     continue;
    //                 }
    //                 QString name = tepData->getDataName();
    //                 QString value = tepData->getDataVariant().toString();

    //                 property.paraNames.push_back(name);
    //                 property.paraContents.push_back(value);
    //             }

    //             listPropertyInfo_.append(property);
    //         }
    //     }

    //     // 整理工况数据  listCaseInfo_
    //     std::map<int, CaseData::mCaseBase*>& _allCases = _modelData->getManager<mCaseManager>(Physical_Case).GetAllCases();
    //     int caseNum = _allCases.size();
    //     for (auto& id2Case : _allCases) {
    //         PartInfo caseinfo;
    //         CaseData::mCaseBase* tempCase = id2Case.second;
    //         if (tempCase != nullptr)
    //         {
    //             //分析工况名
    //             caseinfo.paraNames.push_back("分析类型名");
    //             caseinfo.paraContents.push_back(tempCase->getCaseName());
    //             //分析工况类型
    //             QString casetype = tempCase->getCaseTypeStr();
    //             caseinfo.paraNames.push_back("分析类型");
    //             caseinfo.paraContents.push_back(casetype);
    //             //输出范围
    //            // QString caseOutPutSetName = tempCase->getCaseOutPutSetName();
    //             if (1)//(caseOutPutSetName.isEmpty())
    //             {
    //                 caseinfo.paraNames.push_back("输出范围");
    //                 caseinfo.paraContents.push_back("全部输出");
    //             }
    //             /*else
    //             {
    //                 caseinfo.paraNames.push_back("输出范围");
    //                 caseinfo.paraContents.push_back(caseOutPutSetName);
    //             }*/

    //             mDataList datalist;
    //             //其他参数
    //             tempCase->getParameterList(datalist);

    //             //填充输出数据
    //             const int othercount = datalist.getDataCount();
    //             for (int j = 0; j < othercount; ++j)
    //             {
    //                 mBaseData* tepData = datalist.getData(j);
    //                 if (tepData == nullptr)
    //                 {
    //                     continue;
    //                 }
    //                 QString name = tepData->getDataName();
    //                 QString value = tepData->getDataVariant().toString();

    //                 caseinfo.paraNames.push_back(name);
    //                 caseinfo.paraContents.push_back(value);
    //             }

    //             listCaseInfo_.append(caseinfo);
    //         }
    //     }


    //     // 整理载荷数据  listLoadInfo_
    //     for (auto& id2Case : _allCases) {
    //         PartInfo caseinfo;
    //         CaseData::mCaseBase* tempCase = id2Case.second;
    //         if (tempCase != nullptr)
    //         {
    //             std::unordered_map<int, std::shared_ptr<CaseData::mLoadBase>>& _allLoads = tempCase->GetAllLoads();
    //             for (auto& id2Load : _allLoads) {
    //                 std::shared_ptr<CaseData::mLoadBase> tepLoad = id2Load.second;
    //                 if (tepLoad != nullptr)
    //                 {
    //                     PartInfo load;

    //                     //载荷名
    //                     load.paraNames.push_back("载荷名");
    //                     load.paraContents.push_back(tepLoad->getLoadName());

    //                     //载荷类型
    //                     QString loadtype = tepLoad->getLoadTypeStr();
    //                     load.paraNames.push_back("载荷类型");
    //                     load.paraContents.push_back(loadtype);

    //                     //分析工况
    //                     QString loadcase = "";//mContainerOperation::transformQStringListToQString(tepLoad->_loadcase);
    //                     load.paraNames.push_back("分析工况");
    //                     load.paraContents.push_back(loadcase);

    //                     mDataList datalist;
    //                     //其他参数
    //                     tepLoad->getParameterList(datalist);
    //                     //填充输出数据
    //                     const int othercount = datalist.getDataCount();
    //                     for (int j = 0; j < othercount; ++j)
    //                     {
    //                         mBaseData* tepData = datalist.getData(j);
    //                         if (tepData == nullptr)
    //                         {
    //                             continue;
    //                         }
    //                         QString name = tepData->getDataName();
    //                         QString value = tepData->getDataVariant().toString();

    //                         load.paraNames.push_back(name);
    //                         load.paraContents.push_back(value);
    //                     }
    //                     listLoadInfo_.push_back(load);
    //                 }
    //             }
    //         }
    //     }

    //     // 整理边界数据    listBoundaryInfo_
    //     for (auto& id2Case : _allCases) {
    //         PartInfo caseinfo;
    //         CaseData::mCaseBase* tempCase = id2Case.second;
    //         if (tempCase != nullptr)
    //         {
    //             std::unordered_map<int, std::shared_ptr<CaseData::mBoundaryBase>>& _allLoads = tempCase->GetAllBoundarys();
    //             for (auto& id2Load : _allLoads) {
    //                 std::shared_ptr<CaseData::mBoundaryBase> tepLoad = id2Load.second;
    //                 if (tepLoad != nullptr)
    //                 {
    //                     PartInfo load;

    //                     //载荷名
    //                     load.paraNames.push_back("边界名");
    //                     load.paraContents.push_back(tepLoad->getBoundaryName());

    //                     //载荷类型
    //                     QString loadtype = tepLoad->getBoundaryTypeStr();
    //                     load.paraNames.push_back("边界类型");
    //                     load.paraContents.push_back(loadtype);

    //                     //分析工况
    //                     QString loadcase = "";//mContainerOperation::transformQStringListToQString(tepLoad->_loadcase);
    //                     load.paraNames.push_back("分析工况");
    //                     load.paraContents.push_back(loadcase);

    //                     mDataList datalist;
    //                     //其他参数
    //                     tepLoad->getParameterList(datalist);
    //                     //填充输出数据
    //                     const int othercount = datalist.getDataCount();
    //                     for (int j = 0; j < othercount; ++j)
    //                     {
    //                         mBaseData* tepData = datalist.getData(j);
    //                         if (tepData == nullptr)
    //                         {
    //                             continue;
    //                         }
    //                         QString name = tepData->getDataName();
    //                         QString value = tepData->getDataVariant().toString();

    //                         load.paraNames.push_back(name);
    //                         load.paraContents.push_back(value);
    //                     }
    //                     listBoundaryInfo_.push_back(load);
    //                 }
    //             }
    //         }
    //     }

    //     // 整理连接条件数据    listConnectInfo_
    //     std::map<int, std::shared_ptr<ConnectorData::mConnectorBase>>& _allConnectors = _modelData->getManager<mConnectorManager>(Physical_Connector).GetAllConnectors();
    //     int ConnectorNum = _allConnectors.size();
    //     for (auto& id2Case : _allConnectors) {
    //         PartInfo connectinfo;
    //         std::shared_ptr < ConnectorData::mConnectorBase> tempCase = id2Case.second;
    //         if (tempCase != nullptr)
    //         {
    //             //连接集合名
    //             connectinfo.paraNames.push_back("连接集合名");
    //             connectinfo.paraContents.push_back(tempCase->getConnectorName());

    //             //连接个数
    //             int ncnt = tempCase->getConnectCount();
    //             connectinfo.paraNames.push_back("连接个数");
    //             connectinfo.paraContents.push_back(MxFunctions::mNumberToString(ncnt));

    //             listConnectInfo_.push_back(connectinfo);
    //         }
    //     }

    //     // 整理接触条件数据    listContactInfo_
    //     std::map<int, ContactData::mContactBase*>& _allContacts = _modelData->getManager<mContactManager>(Physical_Contact).GetAllContacts();
    //     int ContactNum = _allContacts.size();
    //     for (auto& id2Case : _allContacts) {
    //         PartInfo contact;
    //         ContactData::mContactBase* tempContact = id2Case.second;
    //         if (tempContact != nullptr)
    //         {
    //             //名称
    //             contact.paraNames.push_back("名称");
    //             contact.paraContents.push_back(tempContact->getContactName());

    //             //类型
    //             QString contype = tempContact->getContactTypeStr();
    //             contact.paraNames.push_back("类型");
    //             contact.paraContents.push_back(contype);

    //             mDataList datalist;
    //             //其他参数
    //             tempContact->getParameterList(datalist);

    //             //填充输出数据
    //             const int othercount = datalist.getDataCount();
    //             for (int j = 0; j < othercount; ++j)
    //             {
    //                 mBaseData* tepData = datalist.getData(j);
    //                 if (tepData == nullptr)
    //                 {
    //                     continue;
    //                 }
    //                 QString name = tepData->getDataName();
    //                 QString value = tepData->getDataVariant().toString();

    //                 contact.paraNames.push_back(name);
    //                 contact.paraContents.push_back(value);
    //             }
    //             listContactInfo_.push_back(contact);
    //         }
    //     }


    //    //QDir exePath(dir);
    //    //QString mxtxt = getmxFileName(dir);

    //    //QFile file(dir + mxtxt);
    //    //if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
    //    //{
    //    //    return;
    //    //}
    //    //QTextStream in(&file);
    //    //in.setCodec("UTF-8");
    //    //QString line;
    //    //while (!in.atEnd())
    //    //{
    //    //    line = in.readLine();
    //    //    if (line.startsWith("*ModelInfo"))
    //    //    {
    //    //        if (!in.atEnd())
    //    //        {
    //    //            int count = in.readLine().toInt();
    //    //            for (int i = 0; i < count; i++)
    //    //            {
    //    //                PartInfo part;

    //    //                //部件参数名称
    //    //                line = in.readLine();
    //    //                QStringList strlist = line.split(";");
    //    //                for (int i = 0; i < strlist.size() - 1; i++)
    //    //                {
    //    //                    part.paraNames.append(strlist.at(i));
    //    //                }
    //    //                //部件参数内容
    //    //                line = in.readLine();
    //    //                strlist = line.split(";");
    //    //                for (int i = 0; i < strlist.size() - 1; i++)
    //    //                {
    //    //                    part.paraContents.append(strlist.at(i));
    //    //                }

    //    //                listPartInfo_.append(part);
    //    //            }
    //    //        }
    //    //    }
    //    //    else if (line.startsWith("*MaterialInfo"))
    //    //    {
    //    //        if (!in.atEnd())
    //    //        {
    //    //            int count = in.readLine().toInt();
    //    //            for (int i = 0; i < count; i++)
    //    //            {
    //    //                PartInfo material;

    //    //                //部件参数名称
    //    //                line = in.readLine();
    //    //                QStringList strlist = line.split(";");
    //    //                for (int i = 0; i < strlist.size() - 1; i++)
    //    //                {
    //    //                    material.paraNames.append(strlist.at(i));
    //    //                }
    //    //                //部件参数内容
    //    //                line = in.readLine();
    //    //                strlist = line.split(";");
    //    //                for (int i = 0; i < strlist.size() - 1; i++)
    //    //                {
    //    //                    material.paraContents.append(strlist.at(i));
    //    //                }

    //    //                listMaterialInfo_.append(material);
    //    //            }
    //    //        }
    //    //    }
    //    //    else if (line.startsWith("*PropertyInfo"))
    //    //    {
    //    //        if (!in.atEnd())
    //    //        {
    //    //            int count = in.readLine().toInt();
    //    //            for (int i = 0; i < count; i++)
    //    //            {
    //    //                PartInfo property;

    //    //                //部件参数名称
    //    //                line = in.readLine();
    //    //                QStringList strlist = line.split(";");
    //    //                for (int i = 0; i < strlist.size() - 1; i++)
    //    //                {
    //    //                    property.paraNames.append(strlist.at(i));
    //    //                }
    //    //                //部件参数内容
    //    //                line = in.readLine();
    //    //                strlist = line.split(";");
    //    //                for (int i = 0; i < strlist.size() - 1; i++)
    //    //                {
    //    //                    property.paraContents.append(strlist.at(i));
    //    //                }

    //    //                listPropertyInfo_.append(property);
    //    //            }
    //    //        }
    //    //    }
    //    //    else if (line.startsWith("*CaseInfo"))
    //    //    {
    //    //        if (!in.atEnd())
    //    //        {
    //    //            int count = in.readLine().toInt();
    //    //            for (int i = 0; i < count; i++)
    //    //            {
    //    //                PartInfo caseinfo;

    //    //                //部件参数名称
    //    //                line = in.readLine();
    //    //                QStringList strlist = line.split(";");
    //    //                for (int i = 0; i < strlist.size() - 1; i++)
    //    //                {
    //    //                    caseinfo.paraNames.append(strlist.at(i));
    //    //                }
    //    //                //部件参数内容
    //    //                line = in.readLine();
    //    //                strlist = line.split(";");
    //    //                for (int i = 0; i < strlist.size() - 1; i++)
    //    //                {
    //    //                    caseinfo.paraContents.append(strlist.at(i));
    //    //                }

    //    //                listCaseInfo_.append(caseinfo);
    //    //            }
    //    //        }
    //    //    }
    //    //    else if (line.startsWith("*LoadInfo"))
    //    //    {
    //    //        if (!in.atEnd())
    //    //        {
    //    //            int count = in.readLine().toInt();
    //    //            for (int i = 0; i < count; i++)
    //    //            {
    //    //                PartInfo load;

    //    //                //部件参数名称
    //    //                line = in.readLine();
    //    //                QStringList strlist = line.split(";");
    //    //                for (int i = 0; i < strlist.size() - 1; i++)
    //    //                {
    //    //                    load.paraNames.append(strlist.at(i));
    //    //                }
    //    //                //部件参数内容
    //    //                line = in.readLine();
    //    //                strlist = line.split(";");
    //    //                for (int i = 0; i < strlist.size() - 1; i++)
    //    //                {
    //    //                    load.paraContents.append(strlist.at(i));
    //    //                }

    //    //                listLoadInfo_.append(load);
    //    //            }
    //    //        }
    //    //    }
    //    //    else if (line.startsWith("*BoundaryInfo"))
    //    //    {
    //    //        if (!in.atEnd())
    //    //        {
    //    //            int count = in.readLine().toInt();
    //    //            for (int i = 0; i < count; i++)
    //    //            {
    //    //                PartInfo boundary;

    //    //                //部件参数名称
    //    //                line = in.readLine();
    //    //                QStringList strlist = line.split(";");
    //    //                for (int i = 0; i < strlist.size() - 1; i++)
    //    //                {
    //    //                    boundary.paraNames.append(strlist.at(i));
    //    //                }
    //    //                //部件参数内容
    //    //                line = in.readLine();
    //    //                strlist = line.split(";");
    //    //                for (int i = 0; i < strlist.size() - 1; i++)
    //    //                {
    //    //                    boundary.paraContents.append(strlist.at(i));
    //    //                }

    //    //                listBoundaryInfo_.append(boundary);
    //    //            }
    //    //        }
    //    //    }
    //    //    else if (line.startsWith("*ConnectInfo"))
    //    //    {
    //    //        if (!in.atEnd())
    //    //        {
    //    //            int count = in.readLine().toInt();
    //    //            for (int i = 0; i < count; i++)
    //    //            {
    //    //                PartInfo connectinfo;

    //    //                //部件参数名称
    //    //                line = in.readLine();
    //    //                QStringList strlist = line.split(";");
    //    //                for (int i = 0; i < strlist.size() - 1; i++)
    //    //                {
    //    //                    connectinfo.paraNames.append(strlist.at(i));
    //    //                }
    //    //                //部件参数内容
    //    //                line = in.readLine();
    //    //                strlist = line.split(";");
    //    //                for (int i = 0; i < strlist.size() - 1; i++)
    //    //                {
    //    //                    connectinfo.paraContents.append(strlist.at(i));
    //    //                }

    //    //                listConnectInfo_.append(connectinfo);
    //    //            }
    //    //        }
    //    //    }
    //    //    else if (line.startsWith("*ContactInfo"))
    //    //    {
    //    //        if (!in.atEnd())
    //    //        {
    //    //            int count = in.readLine().toInt();
    //    //            for (int i = 0; i < count; i++)
    //    //            {
    //    //                PartInfo contact;

    //    //                //部件参数名称
    //    //                line = in.readLine();
    //    //                QStringList strlist = line.split(";");
    //    //                for (int i = 0; i < strlist.size() - 1; i++)
    //    //                {
    //    //                    contact.paraNames.append(strlist.at(i));
    //    //                }
    //    //                //部件参数内容
    //    //                line = in.readLine();
    //    //                strlist = line.split(";");
    //    //                for (int i = 0; i < strlist.size() - 1; i++)
    //    //                {
    //    //                    contact.paraContents.append(strlist.at(i));
    //    //                }

    //    //                listContactInfo_.append(contact);
    //    //            }
    //    //        }
    //    //    }
    //    //}
    //}

    namespace
    {

    }

    void mPostExportWordPanel::getResultInfo()
    {
        REBUILD_PostRend* postRend = getCVM->getPostRenderWidget();
        if (postRend == nullptr) return;
        //if (postRend->getViewportName() != _curViewName)
        //    return;
        auto  postRender = postRend->getPostRender();
        if (postRender == nullptr) return;

        QString postname = postRend->getPostDataName();

        // X1 件2（mPostDataBase 退役）：db 折回 qDbByName 自 1d-D 笔2 起恒空，本函数实际恒走下方早退；早退后的旧链死体随类型退役清除，行为与清理前逐位一致。
        return;
    }

    void mPostExportWordPanel::setHeadline(QString header)
    {
        html_.append(QString("<h1 style='text-align:center; font-size:36px; color:rgb(59,87,125)'>"));
        html_.append(header);
        html_.append("</h1>");
    }

    void mPostExportWordPanel::setSubHeading(QString header)
    {
        html_.append(QString("<h2 style='text-align:center; font-size:24px; color:rgb(59,87,125)'>"));
        html_.append(header);
        html_.append("</h2><br/>");
    }

    void mPostExportWordPanel::setFirstLevelHeading(QString header)
    {
        html_.append(QString("<h2 style='text-align:left; font-size:24px; color:rgb(59,87,125)'>"));
        html_.append(header);
        html_.append("</h2>");
    }

    void mPostExportWordPanel::setTableHeading(QString header, int col)
    {
        QString Col = MxFunctions::mNumberToString(col);
        html_.append(QString("<tr>"));
        html_.append(QString("<td align='center' colspan='%1' style='vertical-align:middle;font-weight:bold; "
            "font-size:24px; border:1px solid rgb(122, 153, 192); background-color:rgb(165, 186, 213)' >").arg(Col));
        html_.append(header);
        html_.append(QString("</td>"));
        html_.append(QString("</tr>"));
    }

    void mPostExportWordPanel::setCellHeaderStyle(int col, QString scale, QString field)
    {
        QString Col = MxFunctions::mNumberToString(col);
        html_.append(QString("<td width=%1 colspan='%2' valign='center' style='vertical-align:middle;font-size:16x;"
            "border:1px solid rgb(122, 153, 192); background-color:rgb(209, 220, 234); text-align:right;'>").arg(scale).arg(Col));
        html_.append(field);
        html_.append(QString("</td>"));
    }

    void mPostExportWordPanel::setCellHeaderStyle(QString scale, QString field)
    {
        html_.append(QString("<td width=%1 valign='center' style='vertical-align:middle;font-size:16x;"
            "border:1px solid rgb(122, 153, 192); background-color:rgb(209, 220, 234); text-align:right;'>").arg(scale));
        html_.append(field);
        html_.append(QString("</td>"));
    }

    void mPostExportWordPanel::setCellContentStyle(int col, QString scale, QString value)
    {
        QString Col = MxFunctions::mNumberToString(col);
        html_.append(QString("<td width=%1 colspan='%2' valign='center' style='vertical-align:middle;"
            "font-size:16px; border: 1px solid rgb(122, 153, 192); text-align:center;'>").arg(scale).arg(Col));
        html_.append(value);
        html_.append(QString("</td>"));
    }

    void mPostExportWordPanel::setCellContentStyle(QString scale, QString value)
    {
        html_.append(QString("<td width=%1 valign='center' style='vertical-align:middle;"
            "font-size:16px; border: 1px solid rgb(122, 153, 192); text-align:center;'>").arg(scale));
        html_.append(value);
        html_.append(QString("</td>"));
    }

    void mPostExportWordPanel::insertTableImage(int col, QString path)
    {
        QString Col = MxFunctions::mNumberToString(col);
        html_.append(QString("<td colspan=%1 style ='text-align:center; border:1px solid rgb(122, 153, 192);'> "
            "<img src='%2'width = '550' height='350'>").arg(Col).arg(path));
        html_.append(QString("</td>"));
    }

    void mPostExportWordPanel::insertImage(QString path)
    {
        QByteArray imageData;
        QBuffer buffer(&imageData);
        buffer.open(QIODevice::WriteOnly);

        QImage image(path);
        image.save(&buffer, "PNG");
        QString base64Image = imageData.toBase64();

        html_.append(QString("<div style = 'text-align:center'> <img src = \"data:image/png;base64,%1\" width = '550' height = '300'vspace='20'> </div>").arg(base64Image));

        //html_.append(QString("<div style = 'text-align:center'> <img src = '%1'width = '550' height = '300'vspace='20'> </div>").arg(path));
    }

    void mPostExportWordPanel::insertImageTitle(QString imageTitle)
    {
        html_.append(QString("<p style ='text-align:center;font-size:16px;'>%1</p>").arg(imageTitle));
        html_.append(QString("<br>"));
    }

    void mPostExportWordPanel::insertText(QString text)
    {
        html_.append(QString("<p style='text-align:left; font-size:16px;'>&nbsp;&nbsp;&nbsp;&nbsp;"));
        html_.append(text);
        html_.append("</p>");
    }

    void mPostExportWordPanel::tableBegin(QString scale)
    {
        html_.append(QString("<table align='center' border='1' cellpadding='4' vspace='50'"
            "style='width:%1; border-collapse:collapse;' >").arg(scale));
    }

    void mPostExportWordPanel::tableEnd()
    {
        html_.append(QString("</table><br>"));
    }

    void mPostExportWordPanel::rowBegin()
    {
        html_.append(QString("<tr>"));
    }

    void mPostExportWordPanel::rowEnd()
    {
        html_.append(QString("</tr>"));
    }

    QStringList mPostExportWordPanel::getPictureListByType(const QString& type) const
    {
        QStringList result;
        PostData::mPostExportWordData* curveData = getExportWordData();
        if (curveData == nullptr)
            return result;
        PostData::Type_WordContent* content = findWordContent(curveData, type);
        if (content == nullptr)
            return result;

        QString imageDir = getExportWordImageDir();
        for (QString picname : content->pictureList)
        {
            result.append(imageDir + "/" + picname);
        }
        return result;
    }

    void mPostExportWordPanel::writePictures(const QString& type)
    {
        //添加用户截图
        QStringList piclist = getPictureListByType(type);
        for (QString imagepath : piclist)
        {
            insertImage(imagepath);

            //写图例
            QFileInfo fi(imagepath);
            QString legend = _pictureDialog->getPictureLegendName(fi.fileName());
            insertImageTitle(legend);
        }
    }

    void mPostExportWordPanel::writeDescriptionContent()
    {
        //写章节标题
        QString header = QString("%1  说明").arg(_contentIndex);
        setFirstLevelHeading(header);

        //写内容
        PostData::mPostExportWordData* curveData = getExportWordData();
        if (curveData != nullptr)
        {
            PostData::Type_WordContent* content = findWordContent(curveData, QString("说明"));
            if (content != nullptr && !content->ContentStr.isEmpty())
                insertText(content->ContentStr);
        }

        //写用户截图
        this->writePictures(QString("说明"));
    }

    void mPostExportWordPanel::collectDescriptionContext(PostData::mPostReportContext& context)
    {
        QString sectionId = "description";
        QString title = QString("%1  说明").arg(_contentIndex);
        PostData::ReportSection section;
        section.id = sectionId;
        section.title = title;

        PostData::mPostExportWordData* curveData = getExportWordData();
        if (curveData != nullptr)
        {
            PostData::Type_WordContent* content = findWordContent(curveData, QString("说明"));
            if (content != nullptr && !content->ContentStr.isEmpty())
            {
                PostData::ReportSectionItem item;
                item.type = PostData::ReportSectionItem::Text;
                item.text.content = content->ContentStr;
                section.items.append(item);
            }
        }

        for (const QString& pic : getPictureListByType(QString("说明")))
        {
            PostData::ReportSectionItem item;
            item.type = PostData::ReportSectionItem::Image;
            item.image.imagePath = pic;
            item.image.caption = _pictureDialog->getPictureLegendName(QFileInfo(pic).fileName());
            section.items.append(item);
            if (!context.resourceImages.contains(pic))
                context.resourceImages.append(pic);
        }

        context.addSection(section);
    }

    void mPostExportWordPanel::writeModelContent()
    {
        //写章节标题
        QString header = QString("%1  模型").arg(_contentIndex);
        setFirstLevelHeading(header);

        //写内容
        PostData::mPostExportWordData* curveData = getExportWordData();
        if (curveData != nullptr)
        {
            PostData::Type_WordContent* content = findWordContent(curveData, QString("模型"));
            if (content != nullptr && !content->ContentStr.isEmpty())
                insertText(content->ContentStr);
        }

        //写文件图片
        //for (int i = 0; i < piclistModel_.size(); i++)
        //{
        //    insertImage(piclistModel_[i]);
        //    QString title = QString("%1.%2 导入几何/网格/计算/结果文件").arg(_contentIndex).arg(i + 1);
        //    insertImageTitle(title);
        //}
        for (int i = 0; i < _modelPics.size(); i++)
        {
            insertImage(_modelPics[i]);
            QString title = QString("%1.%2 导入几何/网格/计算/结果文件").arg(_contentIndex).arg(i + 1);
            insertImageTitle(title);
        }

        //写文件内容
        for (PartInfo part : listPartInfo_)
        {
            tableBegin("100%");
            setTableHeading("部件信息", 2);

            for (int i = 0; i < part.paraNames.size(); i++)
            {
                rowBegin();
                setCellHeaderStyle("50%", part.paraNames[i]);
                setCellContentStyle("50%", part.paraContents[i]);
                rowEnd();
            }

            tableEnd();
        }

        //写用户截图
        this->writePictures(QString("模型"));
    }

    void mPostExportWordPanel::collectModelContext(PostData::mPostReportContext& context)
    {
        QString sectionId = "model";
        QString title = QString("%1  模型").arg(_contentIndex);
        PostData::ReportSection section;
        section.id = sectionId;
        section.title = title;

        PostData::mPostExportWordData* curveData = getExportWordData();
        if (curveData != nullptr)
        {
            PostData::Type_WordContent* content = findWordContent(curveData, QString("模型"));
            if (content != nullptr && !content->ContentStr.isEmpty())
            {
                PostData::ReportSectionItem item;
                item.type = PostData::ReportSectionItem::Text;
                item.text.content = content->ContentStr;
                section.items.append(item);
            }
        }

        for (int i = 0; i < _modelPics.size(); i++)
        {
            PostData::ReportSectionItem item;
            item.type = PostData::ReportSectionItem::Image;
            item.image.imagePath = _modelPics[i];
            item.image.caption = QString("%1.%2 导入几何/网格/计算/结果文件").arg(_contentIndex).arg(i + 1);
            section.items.append(item);
            if (!context.resourceImages.contains(_modelPics[i]))
                context.resourceImages.append(_modelPics[i]);
        }

        for (const PartInfo& part : listPartInfo_)
        {
            PostData::ReportTable table;
            table.title = "部件信息";
            table.columnCount = 2;
            for (int i = 0; i < part.paraNames.size(); i++)
            {
                PostData::ReportRow row;
                PostData::ReportCell headerCell;
                headerCell.text = part.paraNames[i];
                headerCell.isHeader = true;
                headerCell.hAlign = "right";
                row.cells.append(headerCell);
                PostData::ReportCell valueCell;
                valueCell.text = part.paraContents[i];
                valueCell.hAlign = "center";
                row.cells.append(valueCell);
                table.rows.append(row);
            }
            PostData::ReportSectionItem item;
            item.type = PostData::ReportSectionItem::Table;
            item.table = table;
            section.items.append(item);
        }

        for (const QString& pic : getPictureListByType(QString("模型")))
        {
            PostData::ReportSectionItem item;
            item.type = PostData::ReportSectionItem::Image;
            item.image.imagePath = pic;
            item.image.caption = _pictureDialog->getPictureLegendName(QFileInfo(pic).fileName());
            section.items.append(item);
            if (!context.resourceImages.contains(pic))
                context.resourceImages.append(pic);
        }

        context.addSection(section);
    }

    void mPostExportWordPanel::writeMaterialContent()
    {
        //写章节标题
        QString header = QString("%1  材料").arg(_contentIndex);
        setFirstLevelHeading(header);

        //写内容
        PostData::mPostExportWordData* curveData = getExportWordData();
        if (curveData != nullptr)
        {
            PostData::Type_WordContent* content = findWordContent(curveData, QString("材料"));
            if (content != nullptr && !content->ContentStr.isEmpty())
                insertText(content->ContentStr);
        }

        //写文件图片
        //for (int i = 0; i < piclistMaterial_.size(); i++)
        //{
        //    insertImage(piclistMaterial_[i]);
        //    QString title = QString("%1.%2 设置材料属性").arg(_contentIndex).arg(i + 1);
        //    insertImageTitle(title);
        //}
        for (int i = 0; i < _materialPics.size(); i++)
        {
            insertImage(_materialPics[i]);
            QString title = QString("%1.%2 设置材料属性").arg(_contentIndex).arg(i + 1);
            insertImageTitle(title);
        }

        //写文件内容
        for (PartInfo material : listMaterialInfo_)
        {
            tableBegin("100%");
            setTableHeading("材料信息", 2);

            for (int i = 0; i < material.paraNames.size(); i++)
            {
                rowBegin();
                setCellHeaderStyle("50%", material.paraNames[i]);
                setCellContentStyle("50%", material.paraContents[i]);
                rowEnd();
            }

            tableEnd();
        }

        //写用户截图
        this->writePictures(QString("材料"));
    }

    void mPostExportWordPanel::collectMaterialContext(PostData::mPostReportContext& context)
    {
        QString sectionId = "material";
        QString title = QString("%1  材料").arg(_contentIndex);
        PostData::ReportSection section;
        section.id = sectionId;
        section.title = title;

        PostData::mPostExportWordData* curveData = getExportWordData();
        if (curveData != nullptr)
        {
            PostData::Type_WordContent* content = findWordContent(curveData, QString("材料"));
            if (content != nullptr && !content->ContentStr.isEmpty())
            {
                PostData::ReportSectionItem item;
                item.type = PostData::ReportSectionItem::Text;
                item.text.content = content->ContentStr;
                section.items.append(item);
            }
        }

        for (int i = 0; i < _materialPics.size(); i++)
        {
            PostData::ReportSectionItem item;
            item.type = PostData::ReportSectionItem::Image;
            item.image.imagePath = _materialPics[i];
            item.image.caption = QString("%1.%2 设置材料属性").arg(_contentIndex).arg(i + 1);
            section.items.append(item);
            if (!context.resourceImages.contains(_materialPics[i]))
                context.resourceImages.append(_materialPics[i]);
        }

        for (const PartInfo& material : listMaterialInfo_)
        {
            PostData::ReportTable table;
            table.title = "材料信息";
            table.columnCount = 2;
            for (int i = 0; i < material.paraNames.size(); i++)
            {
                PostData::ReportRow row;
                PostData::ReportCell headerCell;
                headerCell.text = material.paraNames[i];
                headerCell.isHeader = true;
                headerCell.hAlign = "right";
                row.cells.append(headerCell);
                PostData::ReportCell valueCell;
                valueCell.text = material.paraContents[i];
                valueCell.hAlign = "center";
                row.cells.append(valueCell);
                table.rows.append(row);
            }
            PostData::ReportSectionItem item;
            item.type = PostData::ReportSectionItem::Table;
            item.table = table;
            section.items.append(item);
        }

        for (const QString& pic : getPictureListByType(QString("材料")))
        {
            PostData::ReportSectionItem item;
            item.type = PostData::ReportSectionItem::Image;
            item.image.imagePath = pic;
            item.image.caption = _pictureDialog->getPictureLegendName(QFileInfo(pic).fileName());
            section.items.append(item);
            if (!context.resourceImages.contains(pic))
                context.resourceImages.append(pic);
        }

        context.addSection(section);
    }

    void mPostExportWordPanel::writePropertyContent()
    {
        //写章节标题
        QString header = QString("%1  截面属性").arg(_contentIndex);
        setFirstLevelHeading(header);

        //写内容
        PostData::mPostExportWordData* curveData = getExportWordData();
        if (curveData != nullptr)
        {
            PostData::Type_WordContent* content = findWordContent(curveData, QString("截面属性"));
            if (content != nullptr && !content->ContentStr.isEmpty())
                insertText(content->ContentStr);
        }

        //写文件图片
        //for (int i = 0; i < piclistProperty_.size(); i++)
        //{
        //    insertImage(piclistProperty_[i]);
        //    QString title = QString("%1.%2 设置截面属性").arg(_contentIndex).arg(i + 1);
        //    insertImageTitle(title);
        //}
        for (int i = 0; i < _propertyPics.size(); i++)
        {
            insertImage(_propertyPics[i]);
            QString title = QString("%1.%2 设置截面属性").arg(_contentIndex).arg(i + 1);
            insertImageTitle(title);
        }

        //写文件内容
        for (PartInfo property : listPropertyInfo_)
        {
            tableBegin("100%");
            setTableHeading("截面属性信息", 2);

            for (int i = 0; i < property.paraNames.size(); i++)
            {
                rowBegin();
                setCellHeaderStyle("50%", property.paraNames[i]);
                setCellContentStyle("50%", property.paraContents[i]);
                rowEnd();
            }

            tableEnd();
        }
        //写用户截图
        this->writePictures(QString("截面属性"));
    }

    void mPostExportWordPanel::collectPropertyContext(PostData::mPostReportContext& context)
    {
        QString sectionId = "property";
        QString title = QString("%1  截面属性").arg(_contentIndex);
        PostData::ReportSection section;
        section.id = sectionId;
        section.title = title;

        PostData::mPostExportWordData* curveData = getExportWordData();
        if (curveData != nullptr)
        {
            PostData::Type_WordContent* content = findWordContent(curveData, QString("截面属性"));
            if (content != nullptr && !content->ContentStr.isEmpty())
            {
                PostData::ReportSectionItem item;
                item.type = PostData::ReportSectionItem::Text;
                item.text.content = content->ContentStr;
                section.items.append(item);
            }
        }

        for (int i = 0; i < _propertyPics.size(); i++)
        {
            PostData::ReportSectionItem item;
            item.type = PostData::ReportSectionItem::Image;
            item.image.imagePath = _propertyPics[i];
            item.image.caption = QString("%1.%2 设置截面属性").arg(_contentIndex).arg(i + 1);
            section.items.append(item);
            if (!context.resourceImages.contains(_propertyPics[i]))
                context.resourceImages.append(_propertyPics[i]);
        }

        for (const PartInfo& property : listPropertyInfo_)
        {
            PostData::ReportTable table;
            table.title = "截面属性信息";
            table.columnCount = 2;
            for (int i = 0; i < property.paraNames.size(); i++)
            {
                PostData::ReportRow row;
                PostData::ReportCell headerCell;
                headerCell.text = property.paraNames[i];
                headerCell.isHeader = true;
                headerCell.hAlign = "right";
                row.cells.append(headerCell);
                PostData::ReportCell valueCell;
                valueCell.text = property.paraContents[i];
                valueCell.hAlign = "center";
                row.cells.append(valueCell);
                table.rows.append(row);
            }
            PostData::ReportSectionItem item;
            item.type = PostData::ReportSectionItem::Table;
            item.table = table;
            section.items.append(item);
        }

        for (const QString& pic : getPictureListByType(QString("截面属性")))
        {
            PostData::ReportSectionItem item;
            item.type = PostData::ReportSectionItem::Image;
            item.image.imagePath = pic;
            item.image.caption = _pictureDialog->getPictureLegendName(QFileInfo(pic).fileName());
            section.items.append(item);
            if (!context.resourceImages.contains(pic))
                context.resourceImages.append(pic);
        }

        context.addSection(section);
    }

    void mPostExportWordPanel::writeCaseContent()
    {
        //写章节标题
        QString header = QString("%1  分析工况").arg(_contentIndex);
        setFirstLevelHeading(header);

        //写内容
        PostData::mPostExportWordData* curveData = getExportWordData();
        if (curveData != nullptr)
        {
            PostData::Type_WordContent* content = findWordContent(curveData, QString("分析工况"));
            if (content != nullptr && !content->ContentStr.isEmpty())
                insertText(content->ContentStr);
        }

        //写文件图片
        //for (int i = 0; i < piclistCase_.size(); i++)
        //{
        //    insertImage(piclistCase_[i]);
        //    QString title = QString("%1.%2 工况描述").arg(_contentIndex).arg(i + 1);
        //    insertImageTitle(title);
        //}
        for (int i = 0; i < _casePics.size(); i++)
        {
            insertImage(_casePics[i]);
            QString title = QString("%1.%2 工况描述").arg(_contentIndex).arg(i + 1);
            insertImageTitle(title);
        }

        //写文件内容
        for (PartInfo caseinfo : listCaseInfo_)
        {
            tableBegin("100%");
            setTableHeading("工况信息", 2);

            for (int i = 0; i < caseinfo.paraNames.size(); i++)
            {
                rowBegin();
                setCellHeaderStyle("50%", caseinfo.paraNames[i]);
                setCellContentStyle("50%", caseinfo.paraContents[i]);
                rowEnd();
            }

            tableEnd();
        }
        //写用户截图
        this->writePictures(QString("分析工况"));
    }

    void mPostExportWordPanel::collectCaseContext(PostData::mPostReportContext& context)
    {
        QString sectionId = "case";
        QString title = QString("%1  分析工况").arg(_contentIndex);
        PostData::ReportSection section;
        section.id = sectionId;
        section.title = title;

        PostData::mPostExportWordData* curveData = getExportWordData();
        if (curveData != nullptr)
        {
            PostData::Type_WordContent* content = findWordContent(curveData, QString("分析工况"));
            if (content != nullptr && !content->ContentStr.isEmpty())
            {
                PostData::ReportSectionItem item;
                item.type = PostData::ReportSectionItem::Text;
                item.text.content = content->ContentStr;
                section.items.append(item);
            }
        }

        for (int i = 0; i < _casePics.size(); i++)
        {
            PostData::ReportSectionItem item;
            item.type = PostData::ReportSectionItem::Image;
            item.image.imagePath = _casePics[i];
            item.image.caption = QString("%1.%2 工况描述").arg(_contentIndex).arg(i + 1);
            section.items.append(item);
            if (!context.resourceImages.contains(_casePics[i]))
                context.resourceImages.append(_casePics[i]);
        }

        for (const PartInfo& caseinfo : listCaseInfo_)
        {
            PostData::ReportTable table;
            table.title = "工况信息";
            table.columnCount = 2;
            for (int i = 0; i < caseinfo.paraNames.size(); i++)
            {
                PostData::ReportRow row;
                PostData::ReportCell headerCell;
                headerCell.text = caseinfo.paraNames[i];
                headerCell.isHeader = true;
                headerCell.hAlign = "right";
                row.cells.append(headerCell);
                PostData::ReportCell valueCell;
                valueCell.text = caseinfo.paraContents[i];
                valueCell.hAlign = "center";
                row.cells.append(valueCell);
                table.rows.append(row);
            }
            PostData::ReportSectionItem item;
            item.type = PostData::ReportSectionItem::Table;
            item.table = table;
            section.items.append(item);
        }

        for (const QString& pic : getPictureListByType(QString("分析工况")))
        {
            PostData::ReportSectionItem item;
            item.type = PostData::ReportSectionItem::Image;
            item.image.imagePath = pic;
            item.image.caption = _pictureDialog->getPictureLegendName(QFileInfo(pic).fileName());
            section.items.append(item);
            if (!context.resourceImages.contains(pic))
                context.resourceImages.append(pic);
        }

        context.addSection(section);
    }

    void mPostExportWordPanel::writeLoadContent()
    {
        //写章节标题
        QString header = QString("%1  载荷").arg(_contentIndex);
        setFirstLevelHeading(header);

        //写内容
        PostData::mPostExportWordData* curveData = getExportWordData();
        if (curveData != nullptr)
        {
            PostData::Type_WordContent* content = findWordContent(curveData, QString("载荷"));
            if (content != nullptr && !content->ContentStr.isEmpty())
                insertText(content->ContentStr);
        }

        //写文件图片
        //for (int i = 0; i < piclistLoad_.size(); i++)
        //{
        //    insertImage(piclistLoad_[i]);
        //    QString title = QString("%1.%2 设置载荷条件").arg(_contentIndex).arg(i + 1);
        //    insertImageTitle(title);
        //}
        for (int i = 0; i < _loadPics.size(); i++)
        {
            insertImage(_loadPics[i]);
            QString title = QString("%1.%2 设置载荷条件").arg(_contentIndex).arg(i + 1);
            insertImageTitle(title);
        }

        //写文件内容
        for (PartInfo load : listLoadInfo_)
        {
            tableBegin("100%");
            setTableHeading("载荷信息", 2);

            for (int i = 0; i < load.paraNames.size(); i++)
            {
                rowBegin();
                setCellHeaderStyle("50%", load.paraNames[i]);
                setCellContentStyle("50%", load.paraContents[i]);
                rowEnd();
            }

            tableEnd();
        }

        //写用户截图
        this->writePictures(QString("载荷"));
    }

    void mPostExportWordPanel::collectLoadContext(PostData::mPostReportContext& context)
    {
        QString sectionId = "load";
        QString title = QString("%1  载荷").arg(_contentIndex);
        PostData::ReportSection section;
        section.id = sectionId;
        section.title = title;

        PostData::mPostExportWordData* curveData = getExportWordData();
        if (curveData != nullptr)
        {
            PostData::Type_WordContent* content = findWordContent(curveData, QString("载荷"));
            if (content != nullptr && !content->ContentStr.isEmpty())
            {
                PostData::ReportSectionItem item;
                item.type = PostData::ReportSectionItem::Text;
                item.text.content = content->ContentStr;
                section.items.append(item);
            }
        }

        for (int i = 0; i < _loadPics.size(); i++)
        {
            PostData::ReportSectionItem item;
            item.type = PostData::ReportSectionItem::Image;
            item.image.imagePath = _loadPics[i];
            item.image.caption = QString("%1.%2 设置载荷条件").arg(_contentIndex).arg(i + 1);
            section.items.append(item);
            if (!context.resourceImages.contains(_loadPics[i]))
                context.resourceImages.append(_loadPics[i]);
        }

        for (const PartInfo& load : listLoadInfo_)
        {
            PostData::ReportTable table;
            table.title = "载荷信息";
            table.columnCount = 2;
            for (int i = 0; i < load.paraNames.size(); i++)
            {
                PostData::ReportRow row;
                PostData::ReportCell headerCell;
                headerCell.text = load.paraNames[i];
                headerCell.isHeader = true;
                headerCell.hAlign = "right";
                row.cells.append(headerCell);
                PostData::ReportCell valueCell;
                valueCell.text = load.paraContents[i];
                valueCell.hAlign = "center";
                row.cells.append(valueCell);
                table.rows.append(row);
            }
            PostData::ReportSectionItem item;
            item.type = PostData::ReportSectionItem::Table;
            item.table = table;
            section.items.append(item);
        }

        for (const QString& pic : getPictureListByType(QString("载荷")))
        {
            PostData::ReportSectionItem item;
            item.type = PostData::ReportSectionItem::Image;
            item.image.imagePath = pic;
            item.image.caption = _pictureDialog->getPictureLegendName(QFileInfo(pic).fileName());
            section.items.append(item);
            if (!context.resourceImages.contains(pic))
                context.resourceImages.append(pic);
        }

        context.addSection(section);
    }

    void mPostExportWordPanel::writeBCContent()
    {
        //写章节标题
        QString header = QString("%1  边界").arg(_contentIndex);
        setFirstLevelHeading(header);

        //写内容
        PostData::mPostExportWordData* curveData = getExportWordData();
        if (curveData != nullptr)
        {
            PostData::Type_WordContent* content = findWordContent(curveData, QString("边界"));
            if (content != nullptr && !content->ContentStr.isEmpty())
                insertText(content->ContentStr);
        }

        //写文件图片
        //for (int i = 0; i < piclistBoundary_.size(); i++)
        //{
        //    insertImage(piclistBoundary_[i]);
        //    QString title = QString("%1.%2 设置边界").arg(_contentIndex).arg(i + 1);
        //    insertImageTitle(title);
        //}
        for (int i = 0; i < _boundaryPics.size(); i++)
        {
            insertImage(_boundaryPics[i]);
            QString title = QString("%1.%2 设置边界").arg(_contentIndex).arg(i + 1);
            insertImageTitle(title);
        }

        //写文件内容
        for (PartInfo boundary : listBoundaryInfo_)
        {
            tableBegin("100%");
            setTableHeading("边界信息", 2);

            for (int i = 0; i < boundary.paraNames.size(); i++)
            {
                rowBegin();
                setCellHeaderStyle("50%", boundary.paraNames[i]);
                setCellContentStyle("50%", boundary.paraContents[i]);
                rowEnd();
            }

            tableEnd();
        }

        //写用户截图
        this->writePictures(QString("边界"));
    }

    void mPostExportWordPanel::collectBCContext(PostData::mPostReportContext& context)
    {
        QString sectionId = "boundary";
        QString title = QString("%1  边界").arg(_contentIndex);
        PostData::ReportSection section;
        section.id = sectionId;
        section.title = title;

        PostData::mPostExportWordData* curveData = getExportWordData();
        if (curveData != nullptr)
        {
            PostData::Type_WordContent* content = findWordContent(curveData, QString("边界"));
            if (content != nullptr && !content->ContentStr.isEmpty())
            {
                PostData::ReportSectionItem item;
                item.type = PostData::ReportSectionItem::Text;
                item.text.content = content->ContentStr;
                section.items.append(item);
            }
        }

        for (int i = 0; i < _boundaryPics.size(); i++)
        {
            PostData::ReportSectionItem item;
            item.type = PostData::ReportSectionItem::Image;
            item.image.imagePath = _boundaryPics[i];
            item.image.caption = QString("%1.%2 设置边界").arg(_contentIndex).arg(i + 1);
            section.items.append(item);
            if (!context.resourceImages.contains(_boundaryPics[i]))
                context.resourceImages.append(_boundaryPics[i]);
        }

        for (const PartInfo& boundary : listBoundaryInfo_)
        {
            PostData::ReportTable table;
            table.title = "边界信息";
            table.columnCount = 2;
            for (int i = 0; i < boundary.paraNames.size(); i++)
            {
                PostData::ReportRow row;
                PostData::ReportCell headerCell;
                headerCell.text = boundary.paraNames[i];
                headerCell.isHeader = true;
                headerCell.hAlign = "right";
                row.cells.append(headerCell);
                PostData::ReportCell valueCell;
                valueCell.text = boundary.paraContents[i];
                valueCell.hAlign = "center";
                row.cells.append(valueCell);
                table.rows.append(row);
            }
            PostData::ReportSectionItem item;
            item.type = PostData::ReportSectionItem::Table;
            item.table = table;
            section.items.append(item);
        }

        for (const QString& pic : getPictureListByType(QString("边界")))
        {
            PostData::ReportSectionItem item;
            item.type = PostData::ReportSectionItem::Image;
            item.image.imagePath = pic;
            item.image.caption = _pictureDialog->getPictureLegendName(QFileInfo(pic).fileName());
            section.items.append(item);
            if (!context.resourceImages.contains(pic))
                context.resourceImages.append(pic);
        }

        context.addSection(section);
    }

    void mPostExportWordPanel::writeCNContent()
    {
        //写章节标题
        QString header = QString("%1  连接").arg(_contentIndex);
        setFirstLevelHeading(header);

        //写内容
        PostData::mPostExportWordData* curveData = getExportWordData();
        if (curveData != nullptr)
        {
            PostData::Type_WordContent* content = findWordContent(curveData, QString("连接"));
            if (content != nullptr && !content->ContentStr.isEmpty())
                insertText(content->ContentStr);
        }

        for (int i = 0; i < _connectPics.size(); i++)
        {
            insertImage(_connectPics[i]);
            QString title = QString("%1.%2 设置连接").arg(_contentIndex).arg(i + 1);
            insertImageTitle(title);
        }

        //写文件内容
        for (PartInfo connectinfo : listConnectInfo_)
        {
            tableBegin("100%");
            setTableHeading("连接信息", 2);

            for (int i = 0; i < connectinfo.paraNames.size(); i++)
            {
                rowBegin();
                setCellHeaderStyle("50%", connectinfo.paraNames[i]);
                setCellContentStyle("50%", connectinfo.paraContents[i]);
                rowEnd();
            }

            tableEnd();
        }

        //写用户截图
        this->writePictures(QString("连接"));
    }

    void mPostExportWordPanel::collectCNContext(PostData::mPostReportContext& context)
    {
        QString sectionId = "connector";
        QString title = QString("%1  连接").arg(_contentIndex);
        PostData::ReportSection section;
        section.id = sectionId;
        section.title = title;

        PostData::mPostExportWordData* curveData = getExportWordData();
        if (curveData != nullptr)
        {
            PostData::Type_WordContent* content = findWordContent(curveData, QString("连接"));
            if (content != nullptr && !content->ContentStr.isEmpty())
            {
                PostData::ReportSectionItem item;
                item.type = PostData::ReportSectionItem::Text;
                item.text.content = content->ContentStr;
                section.items.append(item);
            }
        }

        for (int i = 0; i < _connectPics.size(); i++)
        {
            PostData::ReportSectionItem item;
            item.type = PostData::ReportSectionItem::Image;
            item.image.imagePath = _connectPics[i];
            item.image.caption = QString("%1.%2 设置连接").arg(_contentIndex).arg(i + 1);
            section.items.append(item);
            if (!context.resourceImages.contains(_connectPics[i]))
                context.resourceImages.append(_connectPics[i]);
        }

        for (const PartInfo& connectinfo : listConnectInfo_)
        {
            PostData::ReportTable table;
            table.title = "连接信息";
            table.columnCount = 2;
            for (int i = 0; i < connectinfo.paraNames.size(); i++)
            {
                PostData::ReportRow row;
                PostData::ReportCell headerCell;
                headerCell.text = connectinfo.paraNames[i];
                headerCell.isHeader = true;
                headerCell.hAlign = "right";
                row.cells.append(headerCell);
                PostData::ReportCell valueCell;
                valueCell.text = connectinfo.paraContents[i];
                valueCell.hAlign = "center";
                row.cells.append(valueCell);
                table.rows.append(row);
            }
            PostData::ReportSectionItem item;
            item.type = PostData::ReportSectionItem::Table;
            item.table = table;
            section.items.append(item);
        }

        for (const QString& pic : getPictureListByType(QString("连接")))
        {
            PostData::ReportSectionItem item;
            item.type = PostData::ReportSectionItem::Image;
            item.image.imagePath = pic;
            item.image.caption = _pictureDialog->getPictureLegendName(QFileInfo(pic).fileName());
            section.items.append(item);
            if (!context.resourceImages.contains(pic))
                context.resourceImages.append(pic);
        }

        context.addSection(section);
    }

    void mPostExportWordPanel::writeCTContent()
    {
        //写章节标题
        QString header = QString("%1  接触").arg(_contentIndex);
        setFirstLevelHeading(header);

        //写内容
        PostData::mPostExportWordData* curveData = getExportWordData();
        if (curveData != nullptr)
        {
            PostData::Type_WordContent* content = findWordContent(curveData, QString("接触"));
            if (content != nullptr && !content->ContentStr.isEmpty())
                insertText(content->ContentStr);
        }

        for (int i = 0; i < _contactPics.size(); i++)
        {
            insertImage(_contactPics[i]);
            QString title = QString("%1.%2 设置接触").arg(_contentIndex).arg(i + 1);
            insertImageTitle(title);
        }

        //写文件内容
        for (PartInfo contact : listContactInfo_)
        {
            tableBegin("100%");
            setTableHeading("接触信息", 2);

            for (int i = 0; i < contact.paraNames.size(); i++)
            {
                rowBegin();
                setCellHeaderStyle("50%", contact.paraNames[i]);
                setCellContentStyle("50%", contact.paraContents[i]);
                rowEnd();
            }

            tableEnd();
        }

        //写用户截图
        this->writePictures(QString("接触"));
    }

    void mPostExportWordPanel::collectCTContext(PostData::mPostReportContext& context)
    {
        QString sectionId = "contact";
        QString title = QString("%1  接触").arg(_contentIndex);
        PostData::ReportSection section;
        section.id = sectionId;
        section.title = title;

        PostData::mPostExportWordData* curveData = getExportWordData();
        if (curveData != nullptr)
        {
            PostData::Type_WordContent* content = findWordContent(curveData, QString("接触"));
            if (content != nullptr && !content->ContentStr.isEmpty())
            {
                PostData::ReportSectionItem item;
                item.type = PostData::ReportSectionItem::Text;
                item.text.content = content->ContentStr;
                section.items.append(item);
            }
        }

        for (int i = 0; i < _contactPics.size(); i++)
        {
            PostData::ReportSectionItem item;
            item.type = PostData::ReportSectionItem::Image;
            item.image.imagePath = _contactPics[i];
            item.image.caption = QString("%1.%2 设置接触").arg(_contentIndex).arg(i + 1);
            section.items.append(item);
            if (!context.resourceImages.contains(_contactPics[i]))
                context.resourceImages.append(_contactPics[i]);
        }

        for (const PartInfo& contact : listContactInfo_)
        {
            PostData::ReportTable table;
            table.title = "接触信息";
            table.columnCount = 2;
            for (int i = 0; i < contact.paraNames.size(); i++)
            {
                PostData::ReportRow row;
                PostData::ReportCell headerCell;
                headerCell.text = contact.paraNames[i];
                headerCell.isHeader = true;
                headerCell.hAlign = "right";
                row.cells.append(headerCell);
                PostData::ReportCell valueCell;
                valueCell.text = contact.paraContents[i];
                valueCell.hAlign = "center";
                row.cells.append(valueCell);
                table.rows.append(row);
            }
            PostData::ReportSectionItem item;
            item.type = PostData::ReportSectionItem::Table;
            item.table = table;
            section.items.append(item);
        }

        for (const QString& pic : getPictureListByType(QString("接触")))
        {
            PostData::ReportSectionItem item;
            item.type = PostData::ReportSectionItem::Image;
            item.image.imagePath = pic;
            item.image.caption = _pictureDialog->getPictureLegendName(QFileInfo(pic).fileName());
            section.items.append(item);
            if (!context.resourceImages.contains(pic))
                context.resourceImages.append(pic);
        }

        context.addSection(section);
    }

    void mPostExportWordPanel::writeResultContent()
    {
        //写章节标题
        QString header = QString("%1  结果").arg(_contentIndex);
        setFirstLevelHeading(header);

        //写内容
        PostData::mPostExportWordData* curveData = getExportWordData();
        if (curveData != nullptr)
        {
            PostData::Type_WordContent* content = findWordContent(curveData, QString("结果"));
            if (content != nullptr && !content->ContentStr.isEmpty())
                insertText(content->ContentStr);
        }

        //写文件图片
        //for (int i = 0; i < piclistResult_.size(); i++)
        for (int i = 0; i < _resultPics.size(); i++)
        {
            //相对路径
            //insertImage(piclistResult_[i]);

            //base64编码
            insertImage(_resultPics[i]);
            QString title = QString("%1.%2 测试结果").arg(_contentIndex).arg(i + 1);
            insertImageTitle(title);
        }

        //写文件内容
        if (resultInfo_.currentFrame == 0)
            return;
        tableBegin("100%");
        setTableHeading("测试结果", 2);
        rowBegin();
        setCellHeaderStyle("50%", "当前帧");
        QString curframe = MxFunctions::mNumberToString(resultInfo_.currentFrame);
        setCellContentStyle("50%", curframe);
        rowEnd();
        setCellHeaderStyle("50%", "总帧数");
        QString totalframe = MxFunctions::mNumberToString(resultInfo_.frameCount);
        setCellContentStyle("50%", totalframe);
        rowBegin();
        setCellHeaderStyle("50%", "节点总数");
        QString node = MxFunctions::mNumberToString(resultInfo_.nodeNum);
        setCellContentStyle("50%", node);
        rowEnd();
        rowBegin();
        setCellHeaderStyle("50%", "单元总数");
        QString elelment = MxFunctions::mNumberToString(resultInfo_.elementNum);
        setCellContentStyle("50%", elelment);
        rowEnd();
        rowBegin();
        if (resultInfo_.strDiscrete.isEmpty())
        {
            setCellHeaderStyle("50%", "离散阶数");
            QString discrete = MxFunctions::mNumberToString(resultInfo_.intDiscrete);
            setCellContentStyle("50%", discrete);
        }
        else
        {
            setCellHeaderStyle("50%", "离散阶数");
            setCellContentStyle("50%", resultInfo_.strDiscrete);
        }
        rowEnd();
        rowBegin();
        setCellHeaderStyle("50%", "默认最大值");
        QString max = MxFunctions::mNumberToString(resultInfo_.defaultMax);
        setCellContentStyle("50%", max);
        rowEnd();
        rowBegin();
        setCellHeaderStyle("50%", "默认最小值");
        QString min = MxFunctions::mNumberToString(resultInfo_.defaultMin);
        setCellContentStyle("50%", min);
        rowEnd();
        if (fabs(resultInfo_.modalFrequency) > 1e-15)
        {
            rowBegin();
            setCellHeaderStyle("50%", "模态频率");
            QString min = MxFunctions::mNumberToString(resultInfo_.defaultMin);
            setCellContentStyle("50%", min);
            rowEnd();
        }
        if (fabs(resultInfo_.modalEigen) > 1e-15)
        {
            rowBegin();
            setCellHeaderStyle("50%", "模态特征值");
            QString min = MxFunctions::mNumberToString(resultInfo_.defaultMin);
            setCellContentStyle("50%", min);
            rowEnd();
        }
        tableEnd();

        //写用户截图
        this->writePictures(QString("结果"));
    }

    void mPostExportWordPanel::collectResultContext(PostData::mPostReportContext& context)
    {
        QString sectionId = "result";
        QString title = QString("%1  结果").arg(_contentIndex);
        PostData::ReportSection section;
        section.id = sectionId;
        section.title = title;

        PostData::mPostExportWordData* curveData = getExportWordData();
        if (curveData != nullptr)
        {
            PostData::Type_WordContent* content = findWordContent(curveData, QString("结果"));
            if (content != nullptr && !content->ContentStr.isEmpty())
            {
                PostData::ReportSectionItem item;
                item.type = PostData::ReportSectionItem::Text;
                item.text.content = content->ContentStr;
                section.items.append(item);
            }
        }

        for (int i = 0; i < _resultPics.size(); i++)
        {
            PostData::ReportSectionItem item;
            item.type = PostData::ReportSectionItem::Image;
            item.image.imagePath = _resultPics[i];
            item.image.caption = QString("%1.%2 测试结果").arg(_contentIndex).arg(i + 1);
            section.items.append(item);
            if (!context.resourceImages.contains(_resultPics[i]))
                context.resourceImages.append(_resultPics[i]);
        }

        if (resultInfo_.currentFrame != 0)
        {
            PostData::ReportTable table;
            table.title = "测试结果";
            table.columnCount = 2;
            auto addRow = [&](const QString& name, const QString& value) {
                PostData::ReportRow row;
                PostData::ReportCell headerCell;
                headerCell.text = name;
                headerCell.isHeader = true;
                headerCell.hAlign = "right";
                row.cells.append(headerCell);
                PostData::ReportCell valueCell;
                valueCell.text = value;
                valueCell.hAlign = "center";
                row.cells.append(valueCell);
                table.rows.append(row);
            };
            addRow("当前帧", QString::number(resultInfo_.currentFrame));
            addRow("总帧数", QString::number(resultInfo_.frameCount));
            addRow("节点总数", QString::number(resultInfo_.nodeNum));
            addRow("单元总数", QString::number(resultInfo_.elementNum));
            if (resultInfo_.strDiscrete.isEmpty())
                addRow("离散阶数", QString::number(resultInfo_.intDiscrete));
            else
                addRow("离散阶数", resultInfo_.strDiscrete);
            addRow("默认最大值", QString::number(resultInfo_.defaultMax));
            addRow("默认最小值", QString::number(resultInfo_.defaultMin));
            if (fabs(resultInfo_.modalFrequency) > 1e-15)
                addRow("模态频率", QString::number(resultInfo_.modalFrequency));
            if (fabs(resultInfo_.modalEigen) > 1e-15)
                addRow("模态特征值", QString::number(resultInfo_.modalEigen));

            PostData::ReportSectionItem item;
            item.type = PostData::ReportSectionItem::Table;
            item.table = table;
            section.items.append(item);
        }

        for (const QString& pic : getPictureListByType(QString("结果")))
        {
            PostData::ReportSectionItem item;
            item.type = PostData::ReportSectionItem::Image;
            item.image.imagePath = pic;
            item.image.caption = _pictureDialog->getPictureLegendName(QFileInfo(pic).fileName());
            section.items.append(item);
            if (!context.resourceImages.contains(pic))
                context.resourceImages.append(pic);
        }

        context.addSection(section);
    }

    void mPostExportWordPanel::updateUserImages(QString image)
    {
        QListWidgetItem* item = _listWidget->currentItem();
        if (!item)
            return;

        QString context = item->text();

        PostData::mPostExportWordData* curveData = getExportWordData();
        if (curveData == nullptr)
            return;

        PostData::Type_WordContent* content = findWordContent(curveData, context);
        if (content == nullptr)
            return;

        QStringList picnames = content->pictureList;
        picnames.removeOne(image);
        content->pictureList = picnames;
        _pictureDialog->updatePictureList(picnames);
    }

    void mPostExportWordPanel::setCurViewName(const QString& viewName)
    {
        _curViewName = viewName;
    }

    void mPostExportWordPanel::slot_clickContentList(QListWidgetItem* item)
    {
        if (item == nullptr)
            return;

        QString context = item->text();
        setCurrentContentType(context);
        refreshEditorByData(context);

        // 更新列表中选中状态
        PostData::mPostExportWordData* curveData = getExportWordData();
        if (curveData)
            curveData->SetContentListChecked(context, item->checkState() == Qt::Checked);
    }

    void mPostExportWordPanel::slot_textCheckBox(bool ischeck)
    {
        _textEdit->setEnabled(ischeck);

        QString type = currentContentType();
        if (type.isEmpty())
            return;

        PostData::mPostExportWordData* curveData = getExportWordData();
        if (curveData)
            curveData->SetContentTextChecked(type, ischeck);
    }

    void mPostExportWordPanel::slot_textChanged()
    {
        QString type = currentContentType();
        if (type.isEmpty())
            return;

        QString text = _textEdit->toPlainText();

        PostData::mPostExportWordData* curveData = getExportWordData();
        if (curveData)
            curveData->SetContentText(type, text);
    }

    void mPostExportWordPanel::slot_pictureCheckBox(bool ischeck)
    {
        _pushButton_saveView->setEnabled(ischeck);
        _pushButton_editScreenshot->setEnabled(ischeck);

        QString type = currentContentType();
        if (type.isEmpty())
            return;

        PostData::mPostExportWordData* curveData = getExportWordData();
        if (curveData)
            curveData->SetContentPictureChecked(type, ischeck);
    }

    void mPostExportWordPanel::slot_savePictureButton()
    {
        //获取当前激活窗口
        QWidget* subwin = getCVM->activatePostViewport();
        if (subwin == nullptr)
            return;

        QString type = currentContentType();
        if (type.isEmpty())
            return;

        PostData::mPostExportWordData* curveData = getExportWordData();
        if (curveData == nullptr)
            return;

        //截图：抓取桌面整屏后裁剪出视口区域。
        //裁剪基准=渲染控件本体：REBUILD_PostRend 继承 mBaseRend(QWidget)，其全局几何才是
        //可见 GL 视口；activatePostViewport 返回的容器在单视口重构后几何不代表可见视口
        //（2026-11-16 用户实测裁剪偏移实证，crop 尺寸恒 640×480）
        QWidget* grabHost = subwin;
        if (REBUILD_PostRend* rendHost = getCVM->getPostRenderWidget())
            grabHost = rendHost;
        //grabWindow(0) 拿到的是 DWM 合成后的最终画面（logo 水印等叠加层与运行时显示一致），
        //且不需要目标窗口的原生句柄，不会触发 winId() 本地化导致界面闪黑
        QScreen* screen = QGuiApplication::screenAt(grabHost->mapToGlobal(QPoint(0, 0)));
        if (screen == nullptr)
            screen = QGuiApplication::primaryScreen();
        QPixmap fullScreen = screen->grabWindow(0);
        QPoint topLeft = grabHost->mapToGlobal(QPoint(0, 0));
        qreal dpr = fullScreen.devicePixelRatio();
        QRect pixelRect(static_cast<int>(topLeft.x() * dpr), static_cast<int>(topLeft.y() * dpr),
                        static_cast<int>(grabHost->width() * dpr), static_cast<int>(grabHost->height() * dpr));
        QPixmap picture = fullScreen.copy(pixelRect);

        //图像输出格式(默认 PNG)
        QString imageFormat = "PNG";
        if (_comboBox_imageFormat != nullptr && _comboBox_imageFormat->currentText().size() > 0)
            imageFormat = _comboBox_imageFormat->currentText().toUpper();
        QString ext = imageFormat.toLower();
        if (imageFormat == "JPEG")
            ext = "jpg";

        //生成路径及文件名：按视图名称隔离目录
        QString imagesdir = getExportWordImageDir();
        QDir dir(imagesdir);
        if (!dir.exists())
            dir.mkpath(imagesdir);

        //统计所有支持格式的已有文件,避免跨格式重名
        QStringList namelist = dir.entryList(QStringList{ "*.png","*.PNG","*.jpg","*.jpeg","*.JPEG","*.bmp","*.BMP","*.tif","*.tiff","*.TIFF" });
        int namei = namelist.size() + 1;
        QString filename = QString("pic_%1.%2").arg(namei).arg(ext);
        while (namelist.contains(filename))
        {
            namei++;
            filename = QString("pic_%1.%2").arg(namei).arg(ext);
        }

        //保存
        bool issave = picture.save(imagesdir + "/" + filename, imageFormat.toLatin1().constData());
        if (issave)
        {
            mOutputMessage msg(NormalMessage, QString("保存成功！"));
            mGlobalSignals::getInstance()->outputMessageSig(0, QString("保存成功！"), true);

            PostData::Type_WordContent* content = findWordContent(curveData, type);
            if (content)
            {
                content->pictureList.append(filename);
                _pictureDialog->setImageDir(getExportWordImageDir());
                _pictureDialog->updatePictureList(content->pictureList);
            }
        }
        else
        {
            mOutputMessage msg(ErrorMessage, QString("保存失败！"));
            mGlobalSignals::getInstance()->outputMessageSig(0, QString("保存失败！"), true);
        }
    }

    void mPostExportWordPanel::exportAnimationVideo()
    {
        //快捷键生成视频（Ctrl+Shift+V）入口：与"导出动画"按钮同链
        slot_exportAnimation();
    }

    void mPostExportWordPanel::slot_exportAnimation()
    {
        //H3D 走数据导出链路（结果库 → mIONativeH3dExport 适配层 → MxNativeReaders 流式写出），不走屏幕录制
        if (_comboBox_videoFormat->currentText().compare("H3D", Qt::CaseInsensitive) == 0)
        {
            exportAnimationH3D();
            return;
        }

        //当前报告视口的渲染器（帧域解析需语料名）
        mxr::REBUILD_PostRend* postRend = getCVM->getPostRenderWidget();
        if (postRend == nullptr)
            return;

        //帧范围以浮层实时动画（mPostRealtimeAnimWidget）有效帧域为准（W2 指定范围/
        //全帧表映射）；浮层未挂载/域无效回落语料全表帧号域——语料元数据导入完成即有，
        //不依赖渐进装载（渲染侧 frameCount 只数已登记帧，刚导入时可能仅首帧登记，
        //拿它当总数会把范围错塌成 1 帧）
        int fNo = 1;
        int sNo = 1;
        {
            const auto q = MIOFile::findPostCorpusQuery(postRend->getPostDataName());
            if (q && q->valid())
            {
                const std::vector<int> ids = q->frames().ids();
                if (!ids.empty())
                {
                    fNo = *std::min_element(ids.begin(), ids.end());
                    sNo = *std::max_element(ids.begin(), ids.end());
                }
            }
        }
        auto cloudPanel = mPostInfoHub::getInstance()->cloudResultPanel();
        if (cloudPanel != nullptr)
            cloudPanel->realtimeFrameIdDomain(fNo, sNo);   //浮层域命中则覆盖回落值
        if (sNo < fNo)
            sNo = fNo;

        //输出到工作目录,文件名带时间戳避免重名
        QString path = MAppConfiguration::mAppConfiguration::getInstance()->_workingDir;
        QString fileName = QString("报告动画%1").arg(QDateTime::currentDateTime().toString("yyyy-MM-dd-HH-mm-ss"));

        //动画格式:当前视口正在播放的动画(云图/变形/模态/瞬态/多体动力学等)由引擎逐帧录制编码
        QString suffix = "." + _comboBox_videoFormat->currentText().toLower();

        //守卫（无帧/线性动画/单帧）与截帧+串帧主体在共用链（2026-11-24 抽出为
        //exportAnimationFrames：结果页"视频导出"面板/动画页"导出视频"同链复用）
        exportAnimationFrames(path, fileName, suffix, fNo, sNo, 10);
    }

    bool mPostExportWordPanel::exportAnimationFrames(const QString& dirPath, const QString& baseName,
        const QString& suffix, int fNo, int sNo, int fps)
    {
        //检查视频编码依赖
        QString ffmpegDir = QCoreApplication::applicationDirPath() + "/ffmpeg";
        if (!QDir(ffmpegDir).exists())
        {
            MxFunctions::mGlobalSignals::getInstance()->outputMessageSig(2, QString("缺少视频依赖文件，请在安装目录下检查ffmpeg文件夹！"), true);
            return false;
        }

        //截帧链作用对象=当前激活后处理视口：屏幕裁剪只能抓可见视口，activatePostViewport
        //保证其置前（报告链原行为；视频面板侧 resolvePostRend 收养的也是激活视口名）
        mxr::REBUILD_PostRend* postRend = getCVM->getPostRenderWidget();
        if (postRend == nullptr)
            return false;

        QWidget* msWindow = getCVM->activatePostViewport();
        if (msWindow == nullptr)
            return false;

        if (fNo <= 0 && postRend->getPostRender()->frameCount() <= 0)
        {
            MxFunctions::mGlobalSignals::getInstance()->outputMessageSig(2, QString("当前视口无帧数据，无法导出动画"), true);
            return false;
        }
        auto cloudPanel = mPostInfoHub::getInstance()->cloudResultPanel();
        mPostRealtimeAnimWidget* rtAnim = cloudPanel ? cloudPanel->realtimeAnimWidget() : nullptr;
        if (rtAnim != nullptr && rtAnim->mode() != mPostRealtimeAnimWidget::AnimMode::Frame)
        {
            //参数化形态（线性/模态）插值推进不落帧表，seekFrame 驱动的录制链取不到
            //插值帧——改道档位域导出分支（interpolationAdvanced 事件驱动截帧，恒正向
            //完整一轮 1..20 档；2026-11-24 起替代原"线性/正弦动画暂不支持"拦截报错）。
            //其后帧域序列对 Frame 形态行为零变化（FR-07：仅预装载/装载等待与 ffmpeg
            //串帧两段逐字搬移为共用助手，其余语句不动）
            return exportParametricAnimationFrames(postRend, rtAnim, dirPath, baseName, suffix, fps);
        }
        if (sNo < fNo)
            sNo = fNo;
        if (fNo == sNo)
        {
            MxFunctions::mGlobalSignals::getInstance()->outputMessageSig(2, QString("当前结果仅有单帧有效帧（或帧数据仍在渐进装载），无法导出动画"), true);
            return false;
        }

        //输出目录与命名（调用方给定；body 沿用 path/fileName 局部名最小改动）
        QString path = dirPath;
        QDir dir(path);
        if (!dir.exists())
            dir.mkpath(path);
        QString fileName = baseName;
        //值预装载+渐进装载静默等待（FR-08；2026-11-24 抽出为文件局部静态助手
        //preloadAndAwaitFrameData——帧域/参数化两分支共用，语句自本函数原段逐字
        //搬移，失败文案段内直出，消息时机与渠道与现状一致）
        if (!preloadAndAwaitFrameData(postRend, cloudPanel, fNo, sNo))
            return false;
        //注意：不走 notifyRecordingStarted 录制互斥——那会让实时浮层自停，与
        //"正常实时播放+逐帧截取"相抵触；播放期间浮层 tick 照常推帧

        // ===== 主视口逐帧显示+屏幕裁剪截帧（2026-11-20 改道） =====
        // 离线录制链的独立 GL 上下文里帧 2+ 值纹理未能生效（真机实证：直录帧 2+
        // 素模；主视口显示/播放着色正常，先逐帧显示一遍再录也有色）。改道：主
        // 视口逐帧 seek 显示、屏幕裁剪截帧落 PNG，再 ffmpeg 串帧编码（口径同
        // AnimationSystem::FastCaptureVideo）。抓取基准同 slot_savePictureButton：
        // 渲染控件全局几何+DPR（activatePostViewport 容器几何不代表可见视口）
        QWidget* grabHost = postRend;
        QScreen* screen = QGuiApplication::screenAt(grabHost->mapToGlobal(QPoint(0, 0)));
        if (screen == nullptr)
            screen = QGuiApplication::primaryScreen();
        if (screen == nullptr)
        {
            MxFunctions::mGlobalSignals::getInstance()->outputMessageSig(2, QString("未找到屏幕设备，无法截取视口帧"), true);
            return false;
        }
        QString framesDir = path + "/" + fileName;
        QDir().mkpath(framesDir);
        const int captureFps = fps;   // 帧率由调用方给定（报告链传 10，视频面板取帧速率框）
        const auto savedFrame = postRend->getPostRender()->currentFrame();

        MxFunctions::mGlobalSignals::getInstance()->outputMessageSig(0, QString("开始导出动画: %1%2（帧 %3~%4）")
            .arg(fileName).arg(suffix).arg(fNo).arg(sNo), true);

        // 截帧状态自持（shared_ptr，2026-11-20 悬空引用崩溃修复）：延迟截帧
        // lambda 可能在外层函数返回后才触发（ffmpeg 编码阻塞期间遗留定时器迟到
        // 派发）——状态与字符串由 lambda 自持，不借用外层栈引用
        struct FrameCaptureState
        {
            QString framesDir;
            QString fileName;
            QMap<int, int> index;   // 帧号 → 序列号（密集分配）
            int fNo = 0;
            int sNo = 0;
        };
        auto cap = std::make_shared<FrameCaptureState>();
        cap->framesDir = path + "/" + fileName;
        cap->fileName = fileName;
        cap->fNo = fNo;
        cap->sNo = sNo;

        QEventLoop captureLoop;
        auto pr = postRend->getPostRender();

        // 定位起点（播放从当前绑定帧续播）并等首帧上屏（渲染控件首次 Paint=
        // OSG 帧绘制组合完成，150ms 超时兜底）
        pr->seekFrame(fNo, mxr::FrameChangeSource::UserSeek, true);
        {
            FramePaintProbe firstFrameProbe;
            QEventLoop firstFrameWait;
            firstFrameProbe.onPaint = [&firstFrameWait]() { firstFrameWait.quit(); };
            grabHost->installEventFilter(&firstFrameProbe);
            QTimer::singleShot(150, &firstFrameWait, &QEventLoop::quit);
            firstFrameWait.exec();
            grabHost->removeEventFilter(&firstFrameProbe);
        }

        // 起始帧即视频首帧画面（idx 0）：播放前先行截取——播放推进只补帧 2 起
        // （2026-11-20 真机实证：起点不截、Loop 回绕会把帧 1 补成末帧，时序错位）
        QPoint startTopLeft = grabHost->mapToGlobal(QPoint(0, 0));
        const qreal startDpr = screen->devicePixelRatio();
        QRect startPixelRect(static_cast<int>(startTopLeft.x() * startDpr), static_cast<int>(startTopLeft.y() * startDpr),
                             static_cast<int>(grabHost->width() * startDpr), static_cast<int>(grabHost->height() * startDpr));
        screen->grabWindow(0).copy(startPixelRect).save(cap->framesDir + "/" + cap->fileName + "_" +
            QString("%1").arg(0, 8, 10, QChar('0')) + ".png", "PNG");
        cap->index.insert(fNo, 0);

        // 逐帧截取：播放 tick 的 frameChanged（PlayAdvance 源=真实播放推进）→ 等
        // 主视口完成本次渲染 → 屏幕裁剪截帧；[fNo,sNo] 集齐即退出截取循环
        QMetaObject::Connection capConn = connect(pr.get(), &mxr::REBUILD_PostRender::frameChanged,
            this, [this, pr, rtAnim, cap, grabHost, screen, &captureLoop](int f, mxr::FrameChangeSource source)
        {
            if (source != mxr::FrameChangeSource::PlayAdvance) return;
            if (f < cap->fNo || f > cap->sNo || cap->index.contains(f)) return;
            const int idx = cap->index.size();
            cap->index.insert(f, idx);
            // 末帧即停：浮层播放可能配置为 Loop，帧 10 之后回绕帧 1 会被当成
            // 缺的最后一片截进来（时序错位实证——旧序列 [2..10,1] 末帧=帧 1）
            if (f == cap->sNo)
            {
                pr->pause();
                if (rtAnim != nullptr && rtAnim->isPlaying())
                    rtAnim->pausePlayback();
            }
            // 等本帧上屏：bind 已完成，渲染控件下一次 Paint 即新帧组合完成
            // （150ms 超时兜底），Paint 后一个刷新周期 settle 再抓
            QTimer::singleShot(0, this, [this, cap, grabHost, screen, idx, &captureLoop]()
            {
                FramePaintProbe frameProbe;
                QEventLoop framePaintWait;
                frameProbe.onPaint = [&framePaintWait]() { framePaintWait.quit(); };
                grabHost->installEventFilter(&frameProbe);
                QTimer::singleShot(150, &framePaintWait, &QEventLoop::quit);
                framePaintWait.exec();
                grabHost->removeEventFilter(&frameProbe);
                QElapsedTimer frameSettle;
                frameSettle.start();
                while (frameSettle.elapsed() < 16)
                    QCoreApplication::processEvents(QEventLoop::AllEvents, 10);

                QPoint topLeft = grabHost->mapToGlobal(QPoint(0, 0));
                const qreal dpr = screen->devicePixelRatio();
                QRect pixelRect(static_cast<int>(topLeft.x() * dpr), static_cast<int>(topLeft.y() * dpr),
                                static_cast<int>(grabHost->width() * dpr), static_cast<int>(grabHost->height() * dpr));
                QPixmap picture = screen->grabWindow(0).copy(pixelRect);
                picture.save(cap->framesDir + "/" + cap->fileName + "_" + QString("%1").arg(idx, 8, 10, QChar('0')) + ".png", "PNG");
                // 集齐退出：quit 投递锚定 captureLoop（导出函数返回后上下文销毁=
                // 迟到投递自动取消，悬空安全）
                if (cap->index.size() == cap->sNo - cap->fNo + 1)
                    QTimer::singleShot(0, &captureLoop, [&captureLoop]() { captureLoop.quit(); });
            });
        });
        // 看门狗：播放异常停摆时不无限等待
        QTimer captureWatchdog;
        captureWatchdog.setSingleShot(true);
        QObject::connect(&captureWatchdog, &QTimer::timeout, &captureLoop, &QEventLoop::quit);
        captureWatchdog.start(30000);

        // 调用实时动画播放接口正常播放（浮层播放钮真实链：toggled→面板闸→会话 play；
        // 浮层链未拉起会话时直接驱动会话播放兜底）
        if (rtAnim != nullptr)
            rtAnim->setPlayForShot(true);
        if (pr->playbackState() != mxr::PlaybackState::Playing)
            pr->play();

        captureLoop.exec();
        disconnect(capConn);
        captureWatchdog.stop();
        // 停播（会话暂停；浮层在播走停机链复位按钮态）
        pr->pause();
        if (rtAnim != nullptr && rtAnim->isPlaying())
            rtAnim->pausePlayback();
        const int capturedFrames = cap->index.size();

        if (capturedFrames == 0)
        {
            MxFunctions::mGlobalSignals::getInstance()->outputMessageSig(2, QString("播放截帧未取到任何帧画面，已取消导出"), true);
            return false;
        }
        if (capturedFrames < sNo - fNo + 1)
            MxFunctions::mGlobalSignals::getInstance()->outputMessageSig(1, QString("播放截帧不完整（%1/%2 帧），仍按已取帧串帧").arg(capturedFrames).arg(sNo - fNo + 1), true);

        // 还原录制前帧（同离线链"输出动画,还原初始帧"口径）
        pr->seekFrame(savedFrame, mxr::FrameChangeSource::UserSeek, true);

        // ===== ffmpeg 串帧（口径同 AnimationSystem::FastCaptureVideo；共用件已抽出，
        // Python 批量命令 API_Cloud_ExportModal 逐档截帧链同链复用。2026-11-25 合并
        // origin/dev_base：上游同期把同一段编码抽出为文件局部 encodeFrameSequenceWithFfmpeg，
        // 两份实现收口到本共用件，上游帧域/参数化两分支调用点一并改走） =====
        QString encodeError;
        if (!encodeFramesToVideo(framesDir, fileName, path + "/" + fileName + suffix,
            suffix.mid(1), captureFps, &encodeError))
            return false;
        return true;
    }

    bool mPostExportWordPanel::encodeFramesToVideo(const QString& framesDir, const QString& seqBaseName,
        const QString& outFile, const QString& videoFormat, int fps, QString* error)
    {
        const QString videoPath = outFile;
        const QString ffmpegExe = QCoreApplication::applicationDirPath() + "/ffmpeg/ffmpeg.exe";
        const QString seqPattern = framesDir + "/" + seqBaseName + "_%8d.png";
        const QString fmt = videoFormat;

        auto fail = [error, &framesDir](const QString& msg) {
            if (error != nullptr)
                *error = msg;
            MxFunctions::mGlobalSignals::getInstance()->outputMessageSig(2,
                QString("%1，帧序列在: %2").arg(msg).arg(framesDir), true);
            return false;
        };

        if (fmt == "gif")
        {
            // gif 先生成 256 色全局调色盘，再用调色盘输出（两趟，同 FastCaptureVideo）
            const QString palette = QDir::temp().filePath("palette.png");
            QProcess gen;
            gen.setProcessChannelMode(QProcess::ForwardedChannels);
            gen.start(ffmpegExe, { "-framerate", QString::number(fps),
                                   "-i", seqPattern,
                                   "-vf", "palettegen=stats_mode=full",
                                   "-y", palette });
            if (!gen.waitForFinished(-1) || gen.exitCode() != 0)
                return fail(QString("动画串帧失败（ffmpeg 调色盘生成，exit=%1）").arg(gen.exitCode()));
            QProcess use;
            use.setProcessChannelMode(QProcess::ForwardedChannels);
            use.start(ffmpegExe, { "-framerate", QString::number(fps),
                                   "-i", seqPattern,
                                   "-i", palette,
                                   "-lavfi", "paletteuse=dither=bayer",
                                   "-y", videoPath });
            if (!use.waitForFinished(-1) || use.exitCode() != 0)
                return fail(QString("动画串帧失败（ffmpeg gif 编码，exit=%1）").arg(use.exitCode()));
            QFile::remove(palette);
        }
        else
        {
            QStringList encodeArgs;
            encodeArgs << "-framerate" << QString::number(fps)
                       << "-i" << seqPattern;
            //截帧尺寸=视口物理像素（随 DPR 缩放），可能出现奇数边：h264/mpeg2 的
            //yuv420p 要求偶数尺寸，统一截掉不足 1 像素的奇数边（setsar=1 防裁边后
            //被标成非方形像素）；avi/mpeg4 实测容忍奇数（1850x859 可播），不动
            const QString evenScale = "scale=trunc(iw/2)*2:trunc(ih/2)*2,setsar=1";
            if (fmt == "avi")
            {
                encodeArgs << "-pix_fmt" << "yuv420p"
                           << "-q:v" << "2"
                           << "-c:v" << "mpeg4";
            }
            else if (fmt == "mpeg")
            {
                encodeArgs << "-f" << "mpegts"
                           << "-vf" << evenScale;
            }
            else
            {
                encodeArgs << "-pix_fmt" << "yuv420p";
            }
            if (fmt == "mp4")
            {
                //mp4 必须走 H.264（h264_mf，随包 ffmpeg 未编 libx264）：mpeg4(mp4v)
                //装进 mp4 文件本身合法（VLC 可播），但 Windows 自带播放器（电影和
                //电视/WMP）的 MP4 解码管线只认 H.264/HEVC，实测打不开——AVI 容器
                //同编码可播属另一条老解码路（2026-11-24 用户真机实证）。h264_mf 输出
                //Constrained Baseline 通用可播；默认码率偏低，固定 8M 保云图渐变色质量
                encodeArgs << "-vf" << evenScale
                           << "-c:v" << "h264_mf"
                           << "-b:v" << "8000k";
            }
            else if (fmt == "mpeg")
                encodeArgs << "-c:v" << "mpeg2video";

            encodeArgs << "-y" << videoPath;

            QProcess encodeProc;
            encodeProc.setProcessChannelMode(QProcess::ForwardedChannels);
            encodeProc.start(ffmpegExe, encodeArgs);
            //退出码一并检查：waitForFinished 只保证进程结束，ffmpeg 编码失败（非零
            //退出）会留下残缺文件，此前误报"动画导出完成"
            if (!encodeProc.waitForFinished(-1) || encodeProc.exitCode() != 0)
                return fail(QString("动画串帧失败（ffmpeg 编码，exit=%1）").arg(encodeProc.exitCode()));
        }
        MxFunctions::mGlobalSignals::getInstance()->outputMessageSig(0, QString("动画导出完成: %1").arg(videoPath), true);
        return true;
    }

    bool mPostExportWordPanel::exportParametricAnimationFrames(mxr::REBUILD_PostRend* postRend,
        mPostRealtimeAnimWidget* rtAnim, const QString& path, const QString& fileName,
        const QString& suffix, int fps)
    {
        //① 帧域单源重解析（Q4：入口传入范围值不参与导出——域仅用于单帧守卫与值
        //预读范围；语句复用 slot_exportAnimation 同式：语料全表 min/max 起底→浮层
        //有效域命中覆盖→修正。语料元数据导入完成即有，不依赖渐进装载）
        int fNo = 1;
        int sNo = 1;
        {
            const auto q = MIOFile::findPostCorpusQuery(postRend->getPostDataName());
            if (q && q->valid())
            {
                const std::vector<int> ids = q->frames().ids();
                if (!ids.empty())
                {
                    fNo = *std::min_element(ids.begin(), ids.end());
                    sNo = *std::max_element(ids.begin(), ids.end());
                }
            }
        }
        auto cloudPanel = mPostInfoHub::getInstance()->cloudResultPanel();
        if (cloudPanel != nullptr)
            cloudPanel->realtimeFrameIdDomain(fNo, sNo);   //浮层域命中则覆盖回落值
        if (sNo < fNo)
            sNo = fNo;
        if (fNo == sNo)
        {
            MxFunctions::mGlobalSignals::getInstance()->outputMessageSig(2, QString("当前结果仅有单帧有效帧（或帧数据仍在渐进装载），无法导出动画"), true);
            return false;
        }

        auto pr = postRend->getPostRender();

        //② 状态快照（FR-06 帧+档双还原用；R1 定位前快照——savedFrame=导出前绑定帧，
        //savedStep/savedDirection=导出前档位/方向，导出结束还原到该"帧+档"画面）
        const auto savedFrame = pr->currentFrame();
        const int savedStep = rtAnim->step();
        const int savedDirection = rtAnim->direction();

        //③ 定位语料域第一帧（R1：导出内容恒为第一帧形变的插值轮，对齐帧域导出
        //"先定位域首帧再截帧"现状；先于值保障——FR-08 保障对象=定位后的第一帧。
        //帧未装载时 seekFrame 走 bind-first 语义：账本已定位+后台装载入队返回 false，
        //待④装载等待就绪后由下方收口）
        pr->seekFrame(fNo, mxr::FrameChangeSource::UserSeek, true);

        //④ 值保障（FR-08：全域预读+渐进装载等待，帧域链同款共用助手——预读失败/
        //装载超时按现有文案取消，不产出文件；R1 装载等待随之覆盖定位后首帧的就绪需要）
        if (!preloadAndAwaitFrameData(postRend, cloudPanel, fNo, sNo))
            return false;

        //定位首帧收口（无条件补绑：③未装载时 bind 败于未就绪——仅入账+入队，就绪后
        //需重入 bind 才换装上屏；且④装载等待 processEvents 期间用户切帧会漂移绑定，
        //统一重定位保证承载/截帧前绑定恒为语料首帧，帧域链"预读就绪后 seekFrame"同式）
        pr->seekFrame(fNo, mxr::FrameChangeSource::UserSeek, true);

        //⑤ 起始消息（形态名按浮层形态映射：Linear=线性 / Sine=模态，一轮 20 档口径）
        const QString modeName = (rtAnim->mode() == mPostRealtimeAnimWidget::AnimMode::Sine) ?
            QString("模态") : QString("线性");
        MxFunctions::mGlobalSignals::getInstance()->outputMessageSig(0, QString("开始导出动画: %1%2（%3 一轮 %4 档）")
            .arg(fileName).arg(suffix).arg(modeName).arg(mPostRealtimeAnimWidget::kParamStepCount), true);

        //截帧落盘目录与抓取基准（帧域链同款：渲染控件全局几何+DPR，activatePostViewport
        //容器几何不代表可见视口）
        QWidget* grabHost = postRend;
        QScreen* screen = QGuiApplication::screenAt(grabHost->mapToGlobal(QPoint(0, 0)));
        if (screen == nullptr)
            screen = QGuiApplication::primaryScreen();
        if (screen == nullptr)
        {
            MxFunctions::mGlobalSignals::getInstance()->outputMessageSig(2, QString("未找到屏幕设备，无法截取视口帧"), true);
            pr->seekFrame(savedFrame, mxr::FrameChangeSource::UserSeek, true);   //R1：定位后早退，绑定帧回导出前帧（FR-06 失败路径还原，仅帧口径）
            return false;
        }
        //等定位后首帧上屏（R1：渲染控件首次 Paint=新绑定帧组合完成，150ms 超时兜底
        //——帧域链 seekFrame 后探针同式；补绑至探针间无事件循环重入，不漏捕换装 Paint）
        {
            FramePaintProbe firstFrameProbe;
            QEventLoop firstFrameWait;
            firstFrameProbe.onPaint = [&firstFrameWait]() { firstFrameWait.quit(); };
            grabHost->installEventFilter(&firstFrameProbe);
            QTimer::singleShot(150, &firstFrameWait, &QEventLoop::quit);
            firstFrameWait.exec();
            grabHost->removeEventFilter(&firstFrameProbe);
        }
        QString framesDir = path + "/" + fileName;   //目录创建推迟到承载双断言通过后（F-01：断言失败取消不留空帧序列目录）

        //截帧状态自持（shared_ptr，同帧域链悬空防护口径：延迟截帧 lambda 可能在外层
        //函数返回后才触发——状态与字符串由 lambda 自持，不借用外层栈引用）
        struct StepCaptureState
        {
            QString framesDir;
            QString fileName;
            QMap<int, int> index;   // 档位号(1..20) → 序列号（密集分配；恒正向一轮下键唯一）
        };
        auto cap = std::make_shared<StepCaptureState>();
        cap->framesDir = framesDir;
        cap->fileName = fileName;

        QEventLoop captureLoop;

        //⑥ 起播承载（浮层播放钮真实链：setPlayForShot→面板闸懒生成+待生效应用+
        //重着色+参数下发+定位+play，云图面板零改）
        rtAnim->setPlayForShot(true);
        //承载后双断言（评审 C-02，两个假通过漏洞的封堵）：
        //  a) displayMode 断言——承载链 boundProxy 门拒绝（无云图）时已出
        //     "当前无云图数据，无法生成参数化动画！"文案并复位播放钮，静默兜底；
        //  b) playbackState==Playing 断言——displayMode 残留 ParametricAnimation
        //    （此前手动播过）而承载经面板闸 _curViewName 落到另一视口会话（多视口
        //    归属异常），或录制互斥拒启闸先于形态分诊吞掉 setPlayForShot 时，单看
        //    displayMode 假通过 → 30s 断流 → 看门狗超时产 1 帧坏视频。此两类承载
        //    链无文案，显式提示后取消，不产出文件。
        if (pr->displayMode() != mxr::DisplayMode::ParametricAnimation)
        {
            //R1：定位已改写绑定帧，断言早退前回跳导出前帧（FR-06 失败路径还原，仅帧
            //口径——断言先于⑦参数覆盖，档位/播放参数与首轮评审口径一致无本分支新增泄漏面）
            pr->seekFrame(savedFrame, mxr::FrameChangeSource::UserSeek, true);
            return false;
        }
        if (pr->playbackState() != mxr::PlaybackState::Playing)
        {
            MxFunctions::mGlobalSignals::getInstance()->outputMessageSig(2, QString("参数化动画未能在当前视口起播，已取消导出"), true);
            pr->seekFrame(savedFrame, mxr::FrameChangeSource::UserSeek, true);   //同上：先文案后回跳（FR-06 失败路径还原）
            return false;
        }
        //起播已成立，此后至截起始档（idx 0）间无取消出口——帧序列目录此刻才创建，
        //不产生新的空目录失败路径（F-01）
        QDir().mkpath(framesDir);

        //⑦ 导出专用会话参数覆盖（Q1 锁恒正向完整一轮 1..20、Once 不回绕；全部幂等
        //setter；导出后不回写——面板闸每次点播放整体重下发消化残留，R-03）。
        //2 tick/s=500ms/档：单档截帧最坏约 200ms ≪ tick，事件串行无堆积（R-05，
        //setFrameRate 播放中即时生效）
        auto reassertExportPlayback = [pr]()
        {
            pr->setLoop(false);
            pr->setPingPong(false);
            pr->setPlaybackDirection(1);
            pr->setFrameInterval(1);
            pr->setPlayRange(1, mPostRealtimeAnimWidget::kParamStepCount);
            pr->setFrameRate(kParamCaptureTickFps);
        };
        reassertExportPlayback();

        //⑧ 定位三连到档 1（先例 slot_realtimeInterpolationChanged：positionInterpolation
        //带 Playing 拒绝门故必在 pause 之后），Paint 探针等上屏（150ms 兜底）+16ms
        //settle 后截起始档画面（idx 0——档 1 不依赖事件，首档不吞没；帧域链"起始帧
        //先截"同式）
        pr->pause();
        pr->positionInterpolation(1);
        {
            FramePaintProbe firstStepProbe;
            QEventLoop firstStepWait;
            firstStepProbe.onPaint = [&firstStepWait]() { firstStepWait.quit(); };
            grabHost->installEventFilter(&firstStepProbe);
            QTimer::singleShot(150, &firstStepWait, &QEventLoop::quit);
            firstStepWait.exec();
            grabHost->removeEventFilter(&firstStepProbe);
            QElapsedTimer firstStepSettle;
            firstStepSettle.start();
            while (firstStepSettle.elapsed() < 16)
                QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
        }
        QPoint startTopLeft = grabHost->mapToGlobal(QPoint(0, 0));
        const qreal startDpr = screen->devicePixelRatio();
        QRect startPixelRect(static_cast<int>(startTopLeft.x() * startDpr), static_cast<int>(startTopLeft.y() * startDpr),
                             static_cast<int>(grabHost->width() * startDpr), static_cast<int>(grabHost->height() * startDpr));
        screen->grabWindow(0).copy(startPixelRect).save(cap->framesDir + "/" + cap->fileName + "_" +
            QString("%1").arg(0, 8, 10, QChar('0')) + ".png", "PNG");
        cap->index.insert(1, 0);

        //⑨ 逐档截取：playTick 的 interpolationAdvanced（档位域事件，与帧号域
        //frameChanged 物理隔离不混用）→ 等本档上屏 → 屏幕裁剪截帧；恒正向+步进 1+
        //域[1,20]+Once 下从档 1 起播恰好发射 19 次事件（档 2..20，末档事件先于 Once
        //停机拍），加起始档手工截取共 20 帧
        pr->play();
        QMetaObject::Connection capConn = connect(pr.get(), &mxr::REBUILD_PostRender::interpolationAdvanced,
            this, [this, pr, cap, grabHost, screen, &captureLoop, reassertExportPlayback](int step, int direction)
        {
            //方向/域守卫+去重：非恒正向事件（导出中用户切反向的重下发先达一条
            //direction=-1 事件，评审建议-4）与重复档位只重断言导出参数不截帧——
            //"恒正向"口径由截帧侧也兜住
            if (direction != 1 || step < 1 || step > mPostRealtimeAnimWidget::kParamStepCount
                || cap->index.contains(step))
            {
                reassertExportPlayback();
                return;
            }
            const int idx = cap->index.size();
            cap->index.insert(step, idx);
            // 等本档上屏：setInterpolationParam 为纯状态写（实例 setDeformationScale
            // 扇出），渲染控件下一次 Paint 即新形变组合完成（150ms 超时兜底），Paint
            // 后一个刷新周期 settle 再抓
            QTimer::singleShot(0, this, [cap, grabHost, screen, idx, &captureLoop]()
            {
                FramePaintProbe stepProbe;
                QEventLoop stepPaintWait;
                stepProbe.onPaint = [&stepPaintWait]() { stepPaintWait.quit(); };
                grabHost->installEventFilter(&stepProbe);
                QTimer::singleShot(150, &stepPaintWait, &QEventLoop::quit);
                stepPaintWait.exec();
                grabHost->removeEventFilter(&stepProbe);
                QElapsedTimer stepSettle;
                stepSettle.start();
                while (stepSettle.elapsed() < 16)
                    QCoreApplication::processEvents(QEventLoop::AllEvents, 10);

                QPoint topLeft = grabHost->mapToGlobal(QPoint(0, 0));
                const qreal dpr = screen->devicePixelRatio();
                QRect pixelRect(static_cast<int>(topLeft.x() * dpr), static_cast<int>(topLeft.y() * dpr),
                                static_cast<int>(grabHost->width() * dpr), static_cast<int>(grabHost->height() * dpr));
                QPixmap picture = screen->grabWindow(0).copy(pixelRect);
                picture.save(cap->framesDir + "/" + cap->fileName + "_" + QString("%1").arg(idx, 8, 10, QChar('0')) + ".png", "PNG");
                // 集齐退出：quit 投递锚定 captureLoop（导出函数返回后上下文销毁=
                // 迟到投递自动取消，悬空安全）
                if (cap->index.size() == mPostRealtimeAnimWidget::kParamStepCount)
                    QTimer::singleShot(0, &captureLoop, [&captureLoop]() { captureLoop.quit(); });
            });
        });
        // 看门狗：播放异常停摆（用户拖滑条停役会话/切形态停会话致事件断流等）时
        // 不无限等待，按已取档位降级
        QTimer captureWatchdog;
        captureWatchdog.setSingleShot(true);
        QObject::connect(&captureWatchdog, &QTimer::timeout, &captureLoop, &QEventLoop::quit);
        captureWatchdog.start(30000);

        captureLoop.exec();
        disconnect(capConn);
        captureWatchdog.stop();

        //⑩ 还原（FR-06 帧+档双还原，R1）：停播（会话暂停；浮层在播走停机链复位按钮态
        //——镜像通道自然停机收口通常已复位，此处幂等兜底）；帧还原（seekFrame 回导出前
        //绑定帧——R1 导出前已定位语料域第一帧，帧域链"还原录制前帧"同款口径；先帧后档：
        //bind 换装落定后 positionInterpolation 的档位形变恰落在新绑定实例上，复现导出前
        //"帧+档"画面，先档后帧则会把形变写在导出承载帧实例上）+档位还原
        //（positionInterpolation 仅写档位账本，Paused/Stopped 均放行）+上屏+浮层镜像
        //同步（滑条/读数/方向基线，applyStep emit=false 防环）；会话播放参数不回写
        //（整体重下发机制消化，R-03）
        pr->pause();
        if (rtAnim->isPlaying())
            rtAnim->pausePlayback();
        pr->seekFrame(savedFrame, mxr::FrameChangeSource::UserSeek, true);
        pr->positionInterpolation(savedStep);
        postRend->updatePaint();
        rtAnim->mirrorEngineStep(savedStep, savedDirection);
        const int capturedSteps = cap->index.size();

        //⑪ 收尾判定（帧域链同款口径）
        if (capturedSteps == 0)
        {
            MxFunctions::mGlobalSignals::getInstance()->outputMessageSig(2, QString("播放截帧未取到任何帧画面，已取消导出"), true);
            return false;
        }
        if (capturedSteps < mPostRealtimeAnimWidget::kParamStepCount)
            MxFunctions::mGlobalSignals::getInstance()->outputMessageSig(1, QString("播放截帧不完整（%1/%2 档），仍按已取帧串帧").arg(capturedSteps).arg(mPostRealtimeAnimWidget::kParamStepCount), true);

        //⑫ ffmpeg 串帧（共用件 encodeFramesToVideo，完成消息由它输出；视频帧率仍取入口 fps）
        const QString videoPath = path + "/" + fileName + suffix;
        if (!encodeFramesToVideo(framesDir, fileName, videoPath, suffix.mid(1), fps))
            return false;
        return true;
    }

    void mPostExportWordPanel::slot_animationFinished()
    {
        MxFunctions::mGlobalSignals::getInstance()->outputMessageSig(0, QString("动画录制完成！"), true);
    }

    void mPostExportWordPanel::exportAnimationH3D()
    {
        // H3D 数据导出：结果库取数 → 导出适配层（NativeReadersIO/mIONativeH3dExport）→
        // MxNativeReaders 流式写出，不走屏幕录制。步骤与失败分支见 02-设计方案 §3.2/§3.3：
        // ST-0 忙碌判定 → ST-1 取视口 → ST-2 快照 → ST-3/ST-4 预检 → ST-6 单元预检与确认框 →
        // ST-7 目录与取名 → ST-8 开始 → ST-9/10 取数与写出（进度窗口、可取消）→ ST-11 结果
        // 提示 → ST-12 收尾。全程 GUI 线程（结果库要求 GUI 线程访问），在适配层的检查点
        // 泵事件保持重绘（FR-14 机制见文件头「H3D 数据导出」件）。
        if (_h3dExportBusy)
        {
            const H3dExportFailure busy = h3dFailureOf(H3dExportCode::Busy);
            h3dOutput(h3dLevelOf(busy.code), MIOFile::h3dExportFailureText(busy));
            return;
        }
        _h3dExportBusy = true;

        QPointer<mPostExportWordPanel> self(this);   // 泵事件期间面板可能被析构
        QPointer<H3dProgressDialog> progress;
        H3dRunOutcome outcome;
        try
        {
            outcome = h3dRunExport(this, self, progress);
        }
        catch (const std::bad_alloc&)
        {
            outcome = H3dRunOutcome();   // ST-10e
            outcome.code = H3dExportCode::OutOfMemory;
            outcome.failure = h3dFailureOf(outcome.code);
        }
        catch (...)
        {
            outcome = H3dRunOutcome();   // ST-12 兜底
            outcome.code = H3dExportCode::Unexpected;
            outcome.failure = h3dFailureOf(outcome.code);
        }
        // ST-12 收尾：关闭进度窗口（成功出口已在关窗前置 100%）；清忙碌标记；不改视口当前
        // 帧与云图。恢复播放（02 v0.6 N-29 / 复审 V-5）在窗口关闭之后、只恢复"点击时在播"
        // 的情形；走播放钮真实链，面板闸拒绝重启时保持暂停、不强推。面板已析构的出口不恢复
        //（播放停在点击帧——已知限制 01 6.1 K-6）
        if (!progress.isNull())
        {
            progress->hide();
            progress->deleteLater();
        }
        if (self.isNull())
            return;   // 面板已析构：忙碌标记随对象消亡
        _h3dExportBusy = false;
        if (outcome.resumePlayback)
        {
            const std::shared_ptr<PostWindow::mPost3DResultPanel> cloudPanel =
                PostWindow::mPostInfoHub::getInstance()->cloudResultPanel();
            PostWindow::mPostRealtimeAnimWidget* animWidget =
                cloudPanel != nullptr ? cloudPanel->realtimeAnimWidget() : nullptr;
            if (animWidget != nullptr)
                animWidget->setPlayForShot(true);
        }
        h3dReport(outcome, this);
    }

    QStringList mPostExportWordPanel::findAllAnimationVideos()
    {
        //在工作目录中查找所有已导出的动画文件(报告动画*.avi/mp4/mpeg/gif)，按修改时间倒序
        QStringList result;
        QString path = MAppConfiguration::mAppConfiguration::getInstance()->_workingDir;
        QDir dir(path);
        if (!dir.exists())
            return result;

        const QStringList filters{ "报告动画*.avi", "报告动画*.mp4", "报告动画*.mpeg", "报告动画*.gif" };
        QFileInfoList files;
        for (const QString& filter : filters)
            files.append(dir.entryInfoList(QStringList{ filter }, QDir::Files));

        //按修改时间倒序：最新导出的排在报告最后生成的动画前
        std::sort(files.begin(), files.end(),
            [](const QFileInfo& a, const QFileInfo& b) { return a.lastModified() > b.lastModified(); });

        for (const QFileInfo& fi : files)
            result.append(fi.absoluteFilePath());
        return result;
    }

    void mPostExportWordPanel::slot_editPictureButton()
    {
        // 显示窗口前确保图片目录与当前视图一致
        _pictureDialog->setImageDir(getExportWordImageDir());
        _pictureDialog->show();
    }

    void mPostExportWordPanel::slot_titleCheckBox(bool ischeck)
    {
        _lineEdit_subHeader->setEnabled(ischeck);

        PostData::mPostExportWordData* curveData = getExportWordData();
        if (curveData == nullptr)
            return;
        curveData->_reportShowSubTitle = ischeck;
    }

    void mPostExportWordPanel::slot_personCheckBox(bool ischeck)
    {
        _lineEdit_user->setEnabled(ischeck);

        PostData::mPostExportWordData* curveData = getExportWordData();
        if (curveData == nullptr)
            return;
        curveData->_reportShowUser = ischeck;
    }

    void mPostExportWordPanel::slot_companyCheckBox(bool ischeck)
    {
        _lineEdit_company->setEnabled(ischeck);

        PostData::mPostExportWordData* curveData = getExportWordData();
        if (curveData == nullptr)
            return;
        curveData->_reportShowCompany = ischeck;
    }

    void mPostExportWordPanel::slot_addressCheckBox(bool ischeck)
    {
        _lineEdit_address->setEnabled(ischeck);

        PostData::mPostExportWordData* curveData = getExportWordData();
        if (curveData == nullptr)
            return;
        curveData->_reportShowAddress = ischeck;
    }

    void mPostExportWordPanel::slot_phoneCheckBox(bool ischeck)
    {
        _lineEdit_phone->setEnabled(ischeck);

        PostData::mPostExportWordData* curveData = getExportWordData();
        if (curveData == nullptr)
            return;
        curveData->_reportShowPhone = ischeck;
    }

    void mPostExportWordPanel::slot_titleTextChanged()
    {
        PostData::mPostExportWordData* curveData = getExportWordData();
        if (curveData == nullptr)
            return;
        curveData->_reportSubTitle = _lineEdit_subHeader->text();
    }

    void mPostExportWordPanel::slot_userTextChanged()
    {
        PostData::mPostExportWordData* curveData = getExportWordData();
        if (curveData == nullptr)
            return;
        curveData->_reportUser = _lineEdit_user->text();
    }

    void mPostExportWordPanel::slot_companyTextChanged()
    {
        PostData::mPostExportWordData* curveData = getExportWordData();
        if (curveData == nullptr)
            return;
        curveData->_reportCompany = _lineEdit_company->text();
    }

    void mPostExportWordPanel::slot_addressTextChanged()
    {
        PostData::mPostExportWordData* curveData = getExportWordData();
        if (curveData == nullptr)
            return;
        curveData->_reportAddress = _lineEdit_address->text();
    }

    void mPostExportWordPanel::slot_phoneTextChanged()
    {
        PostData::mPostExportWordData* curveData = getExportWordData();
        if (curveData == nullptr)
            return;
        curveData->_reportPhone = _lineEdit_phone->text();
    }

    void mPostExportWordPanel::slot_generateButton()
    {
        QString exePath = QCoreApplication::applicationDirPath();
        /*QDir report(exePath + "/RePort");
        if (!report.exists())
        {
            MxFunctions::mGlobalSignals::getInstance()->outputMessageSig(2, QString("没有前处理信息,请检查..."), true);
            return;
        }*/

        clearAllContainer();
        getCurrentTime();

        //获取结果信息
        getResultInfo();

        //计算文件：优先取菜单栏导入的计算文件（如 ballDrop.k），无则回退旧版 RePort 目录机制
        mxFileName_ = MechIOFile::mIOFileManager::getInstance()->getReadSolveFileName();
        if (mxFileName_.isEmpty())
        {
            mxFileName_ = getmxFileName(exePath + "/RePort/");
            mxFileName_.replace(".txt", ".mx");
        }
        //仅保留文件名（导入的是完整路径）
        if (!mxFileName_.isEmpty())
            mxFileName_ = QFileInfo(mxFileName_).fileName();

        //获取文件用户图片信息
        getModelImageFiles(exePath + "/RePort/");

        // 收集报告上下文
        PostData::mPostReportContext context;
        QString collectError;
        if (!collectReportContext(context, collectError))
        {
            MxFunctions::mGlobalSignals::getInstance()->outputMessageSig(2, QString("导出报告失败: %1").arg(collectError), true);
            return;
        }

        // 追加已导出的动画文件到报告末尾（无动画文件则跳过）
        context.animationPaths = findAllAnimationVideos();

        // 选择渲染器：直接取下拉框当前项，避免缓存的 _selectedFormat 过期
        if (_comboBox_format != nullptr)
            _selectedFormat = _comboBox_format->currentData().toString();
        PostData::mPostReportRendererFactory* factory = PostData::mPostReportRendererFactory::instance();
        QSharedPointer<PostData::mPostReportRenderer> renderer = factory->createRenderer(_selectedFormat);
        if (renderer.isNull())
        {
            MxFunctions::mGlobalSignals::getInstance()->outputMessageSig(2, QString("不支持的导出格式: %1").arg(_selectedFormat), true);
            return;
        }

        // 获取保存路径
        QString fileFilter = renderer->fileFilter();
        QString defaultSuffix;
        if (fileFilter.contains("*.html"))
            defaultSuffix = ".html";
        else if (fileFilter.contains("*.docx"))
            defaultSuffix = ".docx";
        else if (fileFilter.contains("*.pptx"))
            defaultSuffix = ".pptx";

        QString savePath = QFileDialog::getSaveFileName(nullptr, QString("保存报告"),
            QString("MxSimReport%1").arg(defaultSuffix), fileFilter);
        if (savePath.isEmpty())
            return;
        if (QFileInfo(savePath).suffix().isEmpty())
            savePath.append(defaultSuffix);

        // 渲染并保存
        QString renderError;
        if (!renderer->render(context, savePath, renderError))
        {
            MxFunctions::mGlobalSignals::getInstance()->outputMessageSig(2, QString("导出报告失败: %1").arg(renderError), true);
            return;
        }

        //是否自动打开
        if (_pushButton_open->isChecked()) {
            QDesktopServices::openUrl(QUrl::fromLocalFile(savePath));
        }
    }

    void mPostExportWordPanel::slot_autoOpen()
    {
        QPushButton* btn = qobject_cast<QPushButton*>(sender());
        if (btn == nullptr) return;

        btn->setChecked(!btn->isChecked());
    }

    void mPostExportWordPanel::slot_changeLanguage(int language)
    {
        if (language == 0)
        {
            _contentFold->setTitle(QString::fromUtf8("报告内容"));
            _titleFold->setTitle(QString::fromUtf8("标题信息"));
            _executeFold->setTitle(QString::fromUtf8("执行"));

            _checkBox_text->setText("文本");
            _checkBox_screenshot->setText("截图");

            _checkBox_subheader->setText("副标题");
            _checkBox_user->setText("分析员");
            _checkBox_company->setText("公司");
            _checkBox_addresa->setText("地址");
            _checkBox_phone->setText("电话");
            _pushButton_generator->setText("生成");
            _pushButton_saveView->setText("保存当前视图");
            _pushButton_editScreenshot->setText("编辑截图");
            _pushButton_open->setText("自动打开");
            _pushButton_exportVideo->setText("导出动画");

            // 条目文本按 userData 重写（条目由 initFormatComboBox 按 data 填充）
            if (_comboBox_format)
            {
                int idx = _comboBox_format->findData("Word");
                if (idx >= 0) _comboBox_format->setItemText(idx, "Word");
                idx = _comboBox_format->findData("HTML");
                if (idx >= 0) _comboBox_format->setItemText(idx, "HTML");
                idx = _comboBox_format->findData("PowerPoint");
                if (idx >= 0) _comboBox_format->setItemText(idx, "PowerPoint");
            }
        }
        else if (language == 1)
        {
            _contentFold->setTitle(QString::fromUtf8("Report Content"));
            _titleFold->setTitle(QString::fromUtf8("Title Info"));
            _executeFold->setTitle(QString::fromUtf8("Execute"));

            _checkBox_text->setText("Text");
            _checkBox_screenshot->setText("ScreenShot");

            _checkBox_subheader->setText("SubTitle");
            _checkBox_user->setText("Analyst");
            _checkBox_company->setText("Company");
            _checkBox_addresa->setText("Address");
            _checkBox_phone->setText("Phone");
            _pushButton_generator->setText("Generate");
            _pushButton_saveView->setText("Save View");
            _pushButton_editScreenshot->setText("Edit View");
            _pushButton_open->setText("Auto Open");
            _pushButton_exportVideo->setText("Export Animation");

            if (_comboBox_format)
            {
                int idx = _comboBox_format->findData("Word");
                if (idx >= 0) _comboBox_format->setItemText(idx, "Word");
                idx = _comboBox_format->findData("HTML");
                if (idx >= 0) _comboBox_format->setItemText(idx, "HTML");
                idx = _comboBox_format->findData("PowerPoint");
                if (idx >= 0) _comboBox_format->setItemText(idx, "PowerPoint");
            }
        }
    }

    void mPostExportWordPanel::initFormatComboBox()
    {
        if (_comboBox_format == nullptr)
            return;

        _comboBox_format->clear();
        PostData::mPostReportRendererFactory* factory = PostData::mPostReportRendererFactory::instance();
        //本面板构造可能早于 mMenuWidget::registerAPI()，工厂为空时就地注册内置渲染器，
        //避免 comboBox_format 因初始化顺序而为空（registerRenderer 内部按 name 去重，重复调用安全）
        if (factory->availableNames().isEmpty())
            registerPostExportRenderers();
        QStringList names = factory->availableNames();
        for (const QString& name : names)
        {
            _comboBox_format->addItem(name, name);
        }

        if (_comboBox_format->count() > 0)
        {
            _comboBox_format->setCurrentIndex(0);
            _selectedFormat = _comboBox_format->currentData().toString();
        }
    }

    void mPostExportWordPanel::slot_formatChanged(int index)
    {
        if (_comboBox_format == nullptr)
            return;
        _selectedFormat = _comboBox_format->itemData(index).toString();
    }

    bool mPostExportWordPanel::collectReportContext(PostData::mPostReportContext& context, QString& error)
    {
        // 当前先保持兼容：把现有 HTML 生成逻辑中已收集的数据整理成上下文
        // 后续逐步迁移到 mPostReportDataCollector
        context.clear();

        // Meta
        context.meta.mainTitle = "MxSim仿真分析报告";
        if (_checkBox_subheader->isChecked())
        {
            context.meta.showSubTitle = true;
            context.meta.subTitle = _lineEdit_subHeader->text();
        }
        if (_checkBox_user->isChecked())
        {
            context.meta.showAuthor = true;
            context.meta.author = _lineEdit_user->text();
        }
        if (_checkBox_company->isChecked())
        {
            context.meta.showCompany = true;
            context.meta.company = _lineEdit_company->text();
        }
        if (_checkBox_addresa->isChecked())
        {
            context.meta.showAddress = true;
            context.meta.address = _lineEdit_address->text();
        }
        if (_checkBox_phone->isChecked())
        {
            context.meta.showPhone = true;
            context.meta.phone = _lineEdit_phone->text();
        }
        context.meta.dateTime = testDate_;
        context.meta.mxFileName = mxFileName_;

        // 概述表格
        PostData::ReportSection summarySec;
        summarySec.id = "summary";
        summarySec.title = "用例概述";
        PostData::ReportTable summaryTable;
        summaryTable.title = "用例概述";
        summaryTable.columnCount = 2;

        auto addSummaryRow = [&](const QString& name, const QString& value) {
            PostData::ReportRow row;
            PostData::ReportCell headerCell;
            headerCell.text = name;
            headerCell.isHeader = true;
            headerCell.hAlign = "right";
            row.cells.append(headerCell);
            PostData::ReportCell valueCell;
            valueCell.text = value;
            valueCell.hAlign = "center";
            row.cells.append(valueCell);
            summaryTable.rows.append(row);
        };
        addSummaryRow("计算文件", mxFileName_);
        addSummaryRow("测试时间", testDate_);
        if (context.meta.showAuthor)
            addSummaryRow("分析员", context.meta.author);
        if (context.meta.showCompany)
            addSummaryRow("公司", context.meta.company);
        if (context.meta.showAddress)
            addSummaryRow("地址", context.meta.address);
        if (context.meta.showPhone)
            addSummaryRow("电话", context.meta.phone);

        PostData::ReportSectionItem summaryItem;
        summaryItem.type = PostData::ReportSectionItem::Table;
        summaryItem.table = summaryTable;
        summarySec.items.append(summaryItem);
        context.addSection(summarySec);

        // 各内容章节
        _contentIndex = 0;
        QStringList contentlist = PostCommon::mCommonFunctions::getCheckedItemNames(_listWidget);
        for (QString contentstr : contentlist) {
            _contentIndex++;
            if (contentstr == QString("说明") || contentstr == "Specification") {
                collectDescriptionContext(context);
            }
            else if (contentstr == QString("模型") || contentstr == "Model") {
                collectModelContext(context);
            }
            else if (contentstr == QString("材料") || contentstr == "Material") {
                collectMaterialContext(context);
            }
            else if (contentstr == QString("截面属性") || contentstr == "Property") {
                collectPropertyContext(context);
            }
            else if (contentstr == QString("分析工况") || contentstr == "Case") {
                collectCaseContext(context);
            }
            else if (contentstr == QString("载荷") || contentstr == "Load") {
                collectLoadContext(context);
            }
            else if (contentstr == QString("边界") || contentstr == "Boundary") {
                collectBCContext(context);
            }
            else if (contentstr == QString("连接") || contentstr == "Connect") {
                collectCNContext(context);
            }
            else if (contentstr == QString("接触") || contentstr == "Contact") {
                collectCTContext(context);
            }
            else if (contentstr == QString("结果") || contentstr == "Result") {
                collectResultContext(context);
            }
        }

        return true;
    }

    void mPostExportWordPanel::updatePickFilterAndSymbol(bool flag)
    {
        PreViewportWidget* postRend = getCVM->getPreViewportWidget();
        if (postRend == nullptr) return;
        /*if (postRend->getViewportName() != _curViewName)
            return;*/
        auto  postRender = postRend->renderWidget();
        if (postRender == nullptr) return;

        postRender->setPickFilter(PickFilter::PickNothing);

    }
}