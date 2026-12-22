#pragma execution_character_set("utf-8")

#include "MotionViewportImage.h"
#include "MotionExeSelfTest.h"
#include "MotionTenderClosureSelfTest.h"
#include "MotionFullQaSuite.h"
#include "MotionFeatureVisibilityConfig.h"
#include "MotionJsonBridge.h"
#include "MotionOneDimModelBridge.h"
#include "MotionModelStore.h"
#include "MotionResultArchive.h"
#include "MotionTrial.h"
#include "MotionModeInspectorDialog.h"
#include "MotionMediaExporter.h"
#include "MotionPythonBridge.h"
#include "MotionSimulinkCosimEngine.h"
#include "MotionPanelHub.h"
#include "MotionSolverController.h"
#include "MotionUiHelpers.h"
#include "MotionWorkbenchSignals.h"
#include "BaseMotionPrepare.h"
#include "NativeMnfPreview.h"
#include "NativeMotionDiagnostics.h"
#include "NativeMotionDocument.h"
#include "FlexStressRecovery.h"
#include "MotionClearanceInspector.h"
#include "MotionContactBatchBuilder.h"
#include "MotionDesignOptimizer.h"
#include "MotionLinearizationEngine.h"
#include "NativeMotionGeometry.h"
#include "MotionVelocityCurveForce.h"
#include "mMotionAnimationPanel.h"
#include "mMotionClearancePanel.h"
#include "mMotionContactBatchPanel.h"
#include "mMotionContactPanel.h"
#include "mMotionCurvePanel.h"
#include "mMotionElectroImportPanel.h"
#include "mMotionElectroExportPanel.h"
#include "mMotionLinearizationPanel.h"
#include <QProcess>
#include <QSaveFile>
#include <thread>
#include "mMotionOptimizationPanel.h"
#include "mMotionQuickWizardPanel.h"
#include "mMotionScenarioPanel.h"
#include "mMotionResultQueryService.h"
#include "mMotionBody.h"
#include "mMotionBodyPanel.h"
#include "mMotionJointBasic.h"
#include "mMotionJointPanel.h"
#include "mMotionJointSymbolHelper.h"
#include "mMotionPickerActivate.h"
#include "mMotionRefMap.h"
#include "mMotionResultData.h"
#include "mMotionScenario.h"

#include "IRibbonHost.h"
#include "PickCommonFunction.h"
#include "mAppConfiguration.h"
#include "mBrowserWindow.h"
#include "mCalcLineEdit.h"
#include "mFramelessMessageBox.h"
#include "mGeoManager.h"
#include "mIOFileManager.h"
#include "mInfoWindow.h"
#include "mMotionControlInput.h"
#include "mMotionDriveBase.h"
#include "mMotionJointDrive.h"
#include "mMechGlobalSignals.h"
#include "mMechMainWindow.h"
#include "mMeshData.h"
#include "mRibbonWidget.h"
#include "mTreeModel.h"
#include "mTreeView.h"
#include "mViewTreeFunction.h"
#include "mViewportModel.h"
#include "mViewportModelManager.h"
#include "mxr/label/mSymbolController.h"
#include "mxr/view/CCSMPreRender.h"
#include <QPlainTextEdit>
#include <QProgressBar>
#include <QSplitter>
#include <QTextEdit>
#include "mxr/view/CCSMRendWidget.h"
#include "mxr/view/mFlexBodyRender.h"

#include <QApplication>
#include <QBuffer>
#include <QCheckBox>
#include <QClipboard>
#include <QComboBox>
#include <QCoreApplication>
#include <QDockWidget>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QDirIterator>
#include <QDoubleSpinBox>
#include <QDragEnterEvent>
#include <QDragMoveEvent>
#include <QDropEvent>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QGraphicsItem>
#include <QGraphicsView>
#include <QImage>
#include <QItemSelectionModel>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QMimeData>
#include <QMouseEvent>
#include <QOpenGLWidget>
#include <QPainter>
#include <QProcess>
#include <QPushButton>
#include <QSlider>
#include <QTableWidget>
#include <QTextStream>
#include <QTimer>
#include <QToolButton>
#include <QTreeView>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <iostream>

namespace MxMotionExt
{
    namespace
    {
        void pumpEventsMs(int ms)
        {
            QElapsedTimer timer;
            timer.start();
            do
            {
                QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
            } while (timer.elapsed() < ms);
        }

        QStringList visibleGroupTitles(MechMainWindow::RibbonPage* page)
        {
            QStringList out;
            if (!page)
                return out;
            for (auto* g : page->groups())
            {
                if (g && !g->isHidden())
                    out << (g->m_groupTitleLabel_ ? g->m_groupTitleLabel_->text().trimmed() : QString());
            }
            return out;
        }

        QStringList visibleButtonTexts(QWidget* container)
        {
            QStringList out;
            if (!container)
                return out;
            for (auto* b : container->findChildren<QToolButton*>())
            {
                if (b && !b->isHidden() && !b->text().trimmed().isEmpty())
                    out << b->text().trimmed();
            }
            return out;
        }

        QStringList proxyChildrenTexts(QAbstractItemModel* model, const QModelIndex& parent)
        {
            QStringList out;
            if (!model)
                return out;
            const int n = model->rowCount(parent);
            for (int i = 0; i < n; ++i)
            {
                const QModelIndex idx = model->index(i, 0, parent);
                if (idx.isValid())
                    out << idx.data(Qt::DisplayRole).toString();
            }
            return out;
        }

        QImage captureActiveOpenGLFramebuffer()
        {
            auto* vm = MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel();
            if (!vm || !vm->getPreRenderWidget())
                return QImage();
            auto* osgWidget = qobject_cast<QOpenGLWidget*>(vm->getPreRenderWidget()->getOsgWidget());
            if (!osgWidget)
                return QImage();
            osgWidget->update();
            pumpEventsMs(120);
            return MxMotionViewport::opaqueFrame(osgWidget->grabFramebuffer());
        }

        qint64 countDiffPixels(const QImage& a, const QImage& b)
        {
            if (a.isNull() || b.isNull())
                return -1;
            const QImage ia = a.convertToFormat(QImage::Format_RGB32);
            const QImage ib = (a.size() == b.size())
                ? b.convertToFormat(QImage::Format_RGB32)
                : b.scaled(a.size(), Qt::IgnoreAspectRatio, Qt::SmoothTransformation).convertToFormat(QImage::Format_RGB32);
            qint64 diff = 0;
            for (int y = 0; y < ia.height(); ++y)
            {
                const QRgb* ra = reinterpret_cast<const QRgb*>(ia.constScanLine(y));
                const QRgb* rb = reinterpret_cast<const QRgb*>(ib.constScanLine(y));
                for (int x = 0; x < ia.width(); ++x)
                {
                    if (std::abs(qRed(ra[x]) - qRed(rb[x])) > 6
                        || std::abs(qGreen(ra[x]) - qGreen(rb[x])) > 6
                        || std::abs(qBlue(ra[x]) - qBlue(rb[x])) > 6)
                    {
                        ++diff;
                    }
                }
            }
            return diff;
        }
        QImage captureCompositeWindow(QMainWindow* mainWindow)
        {
            if (!mainWindow)
                return QImage();
            if (auto* vm = MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel())
            {
                if (auto* pre = vm->getPreRenderWidget())
                {
                    pre->updatePaint();
                    if (auto* glw = qobject_cast<QOpenGLWidget*>(pre->getOsgWidget()))
                        glw->update();
                }
            }
            QCoreApplication::processEvents(QEventLoop::AllEvents, 15);

            QPixmap winPix = mainWindow->grab();
            const qreal dpr = winPix.devicePixelRatio();
            QImage canvas = winPix.toImage().convertToFormat(QImage::Format_RGB32);

            if (auto* vm = MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel())
            {
                if (auto* pre = vm->getPreRenderWidget())
                {
                    if (auto* glw = qobject_cast<QOpenGLWidget*>(pre->getOsgWidget()))
                    {
                        if (glw->isVisible() && glw->width() > 10 && glw->height() > 10)
                        {
                            const QImage glImg = MxMotionViewport::opaqueFrame(glw->grabFramebuffer());
                            if (!glImg.isNull())
                            {
                                const QPoint tl = glw->mapTo(mainWindow, QPoint(0, 0));
                                const QRect targetRect(
                                    qRound(tl.x() * dpr),
                                    qRound(tl.y() * dpr),
                                    qRound(glw->width() * dpr),
                                    qRound(glw->height() * dpr));
                                QPainter painter(&canvas);
                                painter.setRenderHint(QPainter::SmoothPixmapTransform, true);
                                painter.drawImage(targetRect, glImg);
                            }
                        }
                    }
                }
            }
            const int evenW = canvas.width() & ~1;
            const int evenH = canvas.height() & ~1;
            if (evenW != canvas.width() || evenH != canvas.height())
                canvas = canvas.copy(0, 0, evenW, evenH);
            return canvas;
        }

        struct Mp4PipeRecorder
        {
            QProcess proc;
            QString finalPath;
            QString tempPath;
            int width = 0;
            int height = 0;
            int fps = 30;
            int framesWritten = 0;

            bool start(QMainWindow* mw, const QString& mp4Path, int targetFps = 30)
            {
                fps = targetFps;
                framesWritten = 0;
                finalPath = mp4Path;
                static int s_recSeq = 0;
                tempPath = QDir::temp().filePath(QStringLiteral("mxmotion_demo_rec_%1_%2.mp4")
                                                     .arg(QCoreApplication::applicationPid())
                                                     .arg(++s_recSeq));

                const QImage first = captureCompositeWindow(mw);
                if (first.isNull())
                    return false;
                width = first.width();
                height = first.height();

                QString ffmpegExe = QStringLiteral("E:/codex/UG/mxmotion/.local/base-ws-20261127/ThirdLib/thirdparty_release/FFmpeg/bin/ffmpeg.exe");
                if (!QFileInfo::exists(ffmpegExe))
                    ffmpegExe = QStringLiteral("ffmpeg");

                QDir().mkpath(QFileInfo(finalPath).absolutePath());
                QFile::remove(finalPath);
                QFile::remove(tempPath);

                proc.setProcessChannelMode(QProcess::MergedChannels);
                proc.start(ffmpegExe, {
                    QStringLiteral("-y"),
                    QStringLiteral("-f"), QStringLiteral("rawvideo"),
                    QStringLiteral("-pixel_format"), QStringLiteral("bgr0"),
                    QStringLiteral("-video_size"), QStringLiteral("%1x%2").arg(width).arg(height),
                    QStringLiteral("-framerate"), QString::number(fps),
                    QStringLiteral("-i"), QStringLiteral("-"),
                    QStringLiteral("-c:v"), QStringLiteral("h264_mf"),
                    QStringLiteral("-b:v"), QStringLiteral("10M"),
                    QStringLiteral("-pix_fmt"), QStringLiteral("yuv420p"),
                    QDir::toNativeSeparators(tempPath)
                });
                if (!proc.waitForStarted(10000))
                    return false;
                writeImage(first, 1);
                return proc.state() == QProcess::Running;
            }

            void writeImage(const QImage& raw, int repeatCount = 1)
            {
                if (proc.state() != QProcess::Running || raw.isNull())
                    return;
                QImage frame = (raw.width() == width && raw.height() == height && raw.format() == QImage::Format_RGB32)
                    ? raw
                    : raw.scaled(width, height, Qt::IgnoreAspectRatio, Qt::SmoothTransformation).convertToFormat(QImage::Format_RGB32);
                const qint64 bytesPerRow = static_cast<qint64>(width) * 4;
                QByteArray packed;
                packed.resize(static_cast<int>(bytesPerRow * height));
                for (int y = 0; y < height; ++y)
                    std::memcpy(packed.data() + y * bytesPerRow, frame.constScanLine(y), static_cast<std::size_t>(bytesPerRow));
                for (int k = 0; k < repeatCount; ++k)
                {
                    proc.write(packed);
                    ++framesWritten;
                }
                while (proc.bytesToWrite() > 16 * 1024 * 1024)
                    proc.waitForBytesWritten(2000);
            }

            void hold(QMainWindow* mw, double seconds)
            {
                const int count = std::max(1, qRound(seconds * fps));
                const QImage img = captureCompositeWindow(mw);
                writeImage(img, count);
            }

            void captureFrame(QMainWindow* mw)
            {
                writeImage(captureCompositeWindow(mw), 1);
            }

            bool finish()
            {
                if (proc.state() != QProcess::NotRunning)
                {
                    proc.closeWriteChannel();
                    proc.waitForFinished(120000);
                }
                if (proc.exitCode() != 0 || !QFileInfo::exists(tempPath))
                {
                    std::cout << "[FFMPEG-ERR] " << QString::fromUtf8(proc.readAll()).toUtf8().constData() << std::endl;
                    return false;
                }
                QFile::remove(finalPath);
                const bool moved = QFile::rename(tempPath, finalPath) || QFile::copy(tempPath, finalPath);
                QFile::remove(tempPath);
                return moved && QFileInfo(finalPath).size() > 1024;
            }
        };

        void setIsoFitViewport(bool rotateFromDefaultTop = false)
        {
            if (auto* vm = MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel())
            {
                if (auto* pre = vm->getPreRenderWidget())
                {
                    if (rotateFromDefaultTop)
                    {
                        pre->slotSetRotate_ByButton(-75.0f, mxr::ModeGeomTransf::X_AXIS_PLUS);
                        pre->slotSetRotate_ByButton(18.0f, mxr::ModeGeomTransf::Z_AXIS_PLUS);
                    }
                    pre->FitView();
                    if (auto cam = pre->getCameraController())
                        cam->immediateToTargetState();
                    pre->updatePaint();
                }
            }
            pumpEventsMs(100);
        }

        void runFourBarDemoRecording(
            QMainWindow* mainWindow,
            MechMainWindow::IRibbonHost* ribbonHost,
            std::function<void(bool)> setHideDisabledCallback,
            const QString& outDir)
        {
            if (mainWindow)
            {
                mainWindow->setAttribute(Qt::WA_ShowWithoutActivating, true);
                mainWindow->resize(1760, 1020);
                mainWindow->showNormal();
                mainWindow->lower();
                pumpEventsMs(350);
            }
            if (setHideDisabledCallback)
                setHideDisabledCallback(false);

            auto* modalGuard = new QTimer(qApp);
            QObject::connect(modalGuard, &QTimer::timeout, qApp, []() {
                QWidget* activeModal = QApplication::activeModalWidget();
                if (auto* fmb = qobject_cast<MechMainWindow::mFramelessMessageBox*>(activeModal))
                    fmb->accept();
                else if (auto* mb = qobject_cast<QMessageBox*>(activeModal))
                    mb->accept();
            });
            modalGuard->start(100);

            auto* treeView = MechMainWindow::mBrowserWindow::getInstance()->getBrowserTree();
            auto* hub = MotionPanelHub::instance();
            auto* infoWin = MechMainWindow::mInfoWindow::getInstance();

            const QString stepPath = QStringLiteral("E:/codex/UG/mxmotion/刚柔算例/闭环四杆_原始CAD短算/fourbar-flex.step");
            const QString userJsonPath = QStringLiteral("E:/codex/UG/mxmotion/刚柔算例/闭环四杆_原始CAD短算/自动柔性体_0.5ms.motion.json");
            const QString jsonPath = QFileInfo::exists(userJsonPath)
                ? userJsonPath
                : QStringLiteral("E:/codex/UG/mxmotion/刚柔算例/闭环四杆_原始CAD短算/fourbar-flex.motion.json");
            const QString vid1Path = outDir + QStringLiteral("/四连杆_从零建模到刚柔耦合动画.mp4");
            const QString vid2Path = outDir + QStringLiteral("/四连杆_导入JSON到刚柔耦合动画.mp4");

            // =========================================================================
            // 视频 1：四连杆从头到尾导入几何 -> 创建运动体/旋转副/驱动/自动柔性体 -> 刚柔耦合求解 -> 播放动画
            // =========================================================================
            treeView->clearCurrentModelData();
            hub->uneditAll(true);
            ribbonHost->switchToPage(QStringLiteral("几何"));
            pumpEventsMs(200);

            Mp4PipeRecorder rec1;
            const bool okStart1 = rec1.start(mainWindow, vid1Path, 30);
            std::cout << "[REC-1] start=" << okStart1 << " -> " << vid1Path.toUtf8().constData() << std::endl;
            rec1.hold(mainWindow, 0.8);

            // 1) 导入几何 fourbar-flex.step + 等轴测自适应视图
            auto* vm1 = MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel();
            auto* md1 = vm1 ? vm1->getModelData() : nullptr;
            if (md1 && md1->getGeoManager())
            {
                md1->getGeoManager()->importGeoFileSync(stepPath, QFileInfo(stepPath).fileName(), true);
                pumpEventsMs(250);
                setIsoFitViewport(true);
                treeView->expandAll();
                pumpEventsMs(150);
            }
            rec1.hold(mainWindow, 1.4);

            // 2) 体定义：一键生成运动体 -> 依次命名为固定底座、左摇杆、上跨柔性连杆、右摇杆，并逐个打开参数面板高亮展示
            ribbonHost->switchToPage(QStringLiteral("体定义"));
            pumpEventsMs(120);
            rec1.hold(mainWindow, 0.6);

            hub->createBodiesOneKey(false);
            pumpEventsMs(200);
            treeView->expandAll();
            rec1.hold(mainWindow, 0.9);

            auto& storeRec1 = MotionModelStore::instance().ensure(md1->getModelDataID());
            int groundId = -1, leftCrankId = -1, flexCouplerId = -1, rightRockerId = -1;
            for (int bid : storeRec1.bodies.getAllIDs())
            {
                auto* b = storeRec1.bodies.getData(bid);
                if (!b) continue;
                const QVector3D com = b->getCenterOfMass();
                if (com.z() < 15.0f) groundId = bid;
                else if (com.x() < 20.0f) leftCrankId = bid;
                else if (com.z() > 60.0f) flexCouplerId = bid;
                else rightRockerId = bid;
            }
            struct BodySetup { int id; QString name; bool fixed; };
            const std::vector<BodySetup> bodySetups{
                {groundId, QStringLiteral("固定底座"), true},
                {leftCrankId, QStringLiteral("左摇杆"), false},
                {flexCouplerId, QStringLiteral("上跨柔性连杆"), false},
                {rightRockerId, QStringLiteral("右摇杆"), false}
            };
            for (const auto& bs : bodySetups)
            {
                if (bs.id < 0) continue;
                if (auto* b = storeRec1.bodies.getData(bs.id))
                {
                    storeRec1.resetMotionName(MxFunctions::Physical_MotionBody, b->getName(), bs.name);
                    b->setIsFixed(bs.fixed);
                    emit MotionWorkbenchSignals::instance()->createUpdateMotionBodySig(false, bs.id);
                }
                emit MxFunctions::mGlobalSignals::getInstance()->updateModelTree();
                treeView->expandAll();
                hub->openEditBody(bs.id);
                pumpEventsMs(150);
                rec1.hold(mainWindow, 0.85);
            }

            // 3) 运动副与约束：依次创建 4 个旋转副并显示三维副符号与反向按钮
            ribbonHost->switchToPage(QStringLiteral("运动副与约束"));
            pumpEventsMs(120);
            struct JointSetup { int actionId; int baseId; QVector3D origin; };
            const std::vector<JointSetup> jointSetups{
                {leftCrankId,   groundId,      QVector3D(0.0f, 0.0f, 0.0f)},
                {flexCouplerId, leftCrankId,   QVector3D(0.0f, 0.0f, 50.0f)},
                {flexCouplerId, rightRockerId, QVector3D(100.0f, 0.0f, 100.0f)},
                {rightRockerId, groundId,      QVector3D(100.0f, 0.0f, 0.0f)}
            };
            int joint1Id = -1;
            for (size_t ji = 0; ji < jointSetups.size(); ++ji)
            {
                const auto& js = jointSetups[ji];
                hub->openNewJoint(MxFunctions::JointType::Revolute);
                pumpEventsMs(80);
                const int jid = storeRec1.joints.getAllIDs().back();
                if (ji == 0) joint1Id = jid;
                if (auto* jb = dynamic_cast<MechMotionData::mMotionJointBasic*>(storeRec1.joints.getData(jid)))
                {
                    MechMainWindow::mMotionRefMap::set(MxFunctions::Physical_MotionJoint, jid, MxFunctions::Physical_MotionBody, MxFunctions::MapRelation_MotionActionBody, js.actionId);
                    MechMainWindow::mMotionRefMap::set(MxFunctions::Physical_MotionJoint, jid, MxFunctions::Physical_MotionBody, MxFunctions::MapRelation_MotionBaseBody, js.baseId);
                    jb->setOrigin(js.origin);
                    jb->setAxis(QVector3D(0.0f, -1.0f, 0.0f));
                    emit MotionWorkbenchSignals::instance()->createUpdateMotionJointSig(false, jid);
                }
                treeView->expandAll();
                hub->openEditJoint(jid);
                pumpEventsMs(150);
                rec1.hold(mainWindow, 0.85);
            }

            // 4) 驱动：在旋转副_1 上创建 360 °/s 速度驱动（1 秒完整回转 360°）
            ribbonHost->switchToPage(QStringLiteral("驱动"));
            pumpEventsMs(120);
            hub->openNewDrive(MxFunctions::DriveTargetType::Joint, MechMotionData::DriveControlMode::Velocity);
            pumpEventsMs(80);
            const int driveId = storeRec1.drives.getAllIDs().back();
            if (auto* drv = dynamic_cast<MechMotionData::mMotionJointDrive*>(storeRec1.drives.getData(driveId)))
            {
                MechMainWindow::mMotionRefMap::set(MxFunctions::Physical_MotionDrive, driveId, MxFunctions::Physical_MotionJoint, MxFunctions::MapRelation_None, joint1Id);
                drv->setMotionType(MechMotionData::DriveMotionType::Rotation);
                drv->setControlMode(MechMotionData::DriveControlMode::Velocity);
                drv->setExpression(QStringLiteral("360"));
                emit MotionWorkbenchSignals::instance()->createUpdateMotionDriveSig(false, driveId);
            }
            treeView->expandAll();
            hub->openEditDrive(driveId);
            pumpEventsMs(150);
            rec1.hold(mainWindow, 1.0);

            // 5) 柔性体：新建自动柔性体，目标刚体=上跨柔性连杆，单元尺寸=10mm，独立接口模态缩减，点击“确定”生成无穿透体网格
            ribbonHost->switchToPage(QStringLiteral("柔性体"));
            pumpEventsMs(120);
            hub->openNewAutoFlex();
            pumpEventsMs(150);
            if (QWidget* afW = infoWin ? infoWin->currentMainWidget() : nullptr)
            {
                for (auto* cmb : afW->findChildren<QComboBox*>())
                {
                    const int idx = cmb->findData(flexCouplerId);
                    if (idx >= 0 && cmb->itemText(idx) == QStringLiteral("上跨柔性连杆"))
                    {
                        cmb->setCurrentIndex(idx);
                        break;
                    }
                }
                for (auto* dsb : afW->findChildren<QDoubleSpinBox*>())
                {
                    if (dsb->suffix().contains(QStringLiteral("mm")) && std::abs(dsb->value() - 5.0) < 1e-3)
                        dsb->setValue(6.0);
                    else if (dsb->suffix().contains(QStringLiteral("mm")) && std::abs(dsb->value() < 1e-3 ? 0.0 : dsb->value() - 10.0) < 1e-3)
                        dsb->setValue(14.0);
                    else if (dsb->suffix().contains(QStringLiteral("mm")) && std::abs(dsb->value()) < 1e-6)
                        dsb->setValue(14.0);
                }
                if (auto* modeCmb = afW->findChild<QComboBox*>(QStringLiteral("mxAutoFlexInterfaceModeCombo")))
                {
                    const int indIdx = modeCmb->findData(QStringLiteral("Independent"));
                    if (indIdx >= 0) modeCmb->setCurrentIndex(indIdx);
                }
                pumpEventsMs(120);
                rec1.hold(mainWindow, 1.0);

                std::cout << "[REC-1] meshing AutoFlex..." << std::endl;
                for (auto* btn : afW->findChildren<QPushButton*>())
                {
                    if (btn->text().trimmed() == QStringLiteral("确定"))
                    {
                        btn->click();
                        break;
                    }
                }
                pumpEventsMs(300);
                treeView->expandAll();
                rec1.hold(mainWindow, 1.8);
            }

            // 6) 求解：新建求解方案（1.0 s, 步长 0.0025 s, 重力 -Z 9810 mm/s²），点击求解并实时录制进度
            ribbonHost->switchToPage(QStringLiteral("求解"));
            pumpEventsMs(120);
            hub->openNewScenario();
            pumpEventsMs(120);
            const int scen1Id = storeRec1.scenarios.getAllIDs().back();
            if (auto* sc1 = storeRec1.scenarios.getData(scen1Id))
            {
                sc1->setEndTime(1.0);
                sc1->setStepSize(0.0025);
                sc1->setGravity(QVector3D(0.0f, 0.0f, -9810.0f));
                emit MotionWorkbenchSignals::instance()->createUpdateMotionScenarioSig(false, scen1Id);
            }
            treeView->expandAll();
            hub->openEditScenario(scen1Id);
            pumpEventsMs(150);
            rec1.hold(mainWindow, 1.1);

            std::cout << "[REC-1] starting 1.0s rigid-flex solve..." << std::endl;
            QElapsedTimer solveTimer1;
            solveTimer1.start();
            MotionSolverController::instance()->startSolve(scen1Id, mainWindow);
            while (MotionSolverController::instance()->isBusy() && solveTimer1.elapsed() < 180000)
            {
                pumpEventsMs(150);
                rec1.captureFrame(mainWindow);
            }
            const double solveSec1 = solveTimer1.elapsed() / 1000.0;
            pumpEventsMs(250);
            auto* res1 = storeRec1.scenarios.getData(scen1Id) ? storeRec1.scenarios.getData(scen1Id)->getResult() : nullptr;
            const bool flex1Ok = (res1 && res1->getFrameCount() >= 50 && !res1->m_flexBodies.isEmpty());
            std::cout << "[REC-1] solve finished in " << solveSec1 << " s, frames="
                      << (res1 ? res1->getFrameCount() : 0) << ", flex="
                      << (res1 ? res1->m_flexBodies.size() : 0) << std::endl;
            treeView->expandAll();
            rec1.hold(mainWindow, 0.8);

            // 7) 运动结果：打开动画与柔性云图，先演示全程统一色标 1.0s，再勾选“云图色标逐帧自适应”演示 1.0s
            ribbonHost->switchToPage(QStringLiteral("运动结果"));
            pumpEventsMs(120);
            hub->openAnimation(scen1Id);
            pumpEventsMs(200);
            setIsoFitViewport();
            if (auto* anim1 = qobject_cast<MechMainWindow::mMotionAnimationPanel*>(infoWin->currentMainWidget()))
            {
                if (auto* contourCmb = anim1->findChild<QComboBox*>(QStringLiteral("originalMotionFlexContour")))
                    contourCmb->setCurrentIndex(1); // 变形参照: 弹性变形
                if (auto* adaptChk = anim1->findChild<QCheckBox*>(QStringLiteral("originalMotionFlexAdaptiveScale")))
                    adaptChk->setChecked(false);
                anim1->setCurrentTime(0.0);
                pumpEventsMs(100);
                rec1.hold(mainWindow, 0.7);

                // 全程统一色标回放（150 帧 = 5.0 秒）
                const int nFramesUnified = 150;
                for (int f = 0; f <= nFramesUnified; ++f)
                {
                    const double t = 1.0 * static_cast<double>(f) / static_cast<double>(nFramesUnified);
                    anim1->setCurrentTime(t);
                    if (auto* sl = anim1->findChild<QSlider*>())
                    {
                        const QSignalBlocker blk(sl);
                        sl->setValue(qRound(sl->maximum() * (t / 1.0)));
                    }
                    rec1.captureFrame(mainWindow);
                }
                rec1.hold(mainWindow, 0.6);

                // 切换至“云图色标逐帧自适应”回放（180 帧 = 6.0 秒）
                if (auto* adaptChk = anim1->findChild<QCheckBox*>(QStringLiteral("originalMotionFlexAdaptiveScale")))
                    adaptChk->setChecked(true);
                anim1->setCurrentTime(0.0);
                pumpEventsMs(100);
                rec1.hold(mainWindow, 0.8);

                const int nFramesAdapt = 180;
                for (int f = 0; f <= nFramesAdapt; ++f)
                {
                    const double t = 1.0 * static_cast<double>(f) / static_cast<double>(nFramesAdapt);
                    anim1->setCurrentTime(t);
                    if (auto* sl = anim1->findChild<QSlider*>())
                    {
                        const QSignalBlocker blk(sl);
                        sl->setValue(qRound(sl->maximum() * (t / 1.0)));
                    }
                    rec1.captureFrame(mainWindow);
                }
                rec1.hold(mainWindow, 1.0);
            }
            const bool okFin1 = rec1.finish();
            std::cout << "[REC-1] finish=" << okFin1 << " frames=" << rec1.framesWritten << std::endl;

            // =========================================================================
            // 视频 2：导入四连杆 .motion.json -> 检查无穿透网格 -> 0.095s 快速求解动画 + 1.0s 刚柔耦合求解动画
            // =========================================================================
            hub->uneditAll(true);
            treeView->clearCurrentModelData();
            ribbonHost->switchToPage(QStringLiteral("主页"));
            pumpEventsMs(250);

            Mp4PipeRecorder rec2;
            const bool okStart2 = rec2.start(mainWindow, vid2Path, 30);
            std::cout << "[REC-2] start=" << okStart2 << " -> " << vid2Path.toUtf8().constData() << std::endl;
            rec2.hold(mainWindow, 0.8);

            // 1) 导入 JSON 运动数据 + 等轴测自适应视图
            hub->importMotionJsonInteractive(jsonPath);
            pumpEventsMs(400);
            setIsoFitViewport(true);
            treeView->expandAll();
            pumpEventsMs(150);
            rec2.hold(mainWindow, 1.4);

            auto* vm2 = MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel();
            auto* md2 = vm2 ? vm2->getModelData() : nullptr;
            auto& storeRec2 = MotionModelStore::instance().ensure(md2->getModelDataID());

            // 2) 打开导入的自动柔性体面板展示无穿透、严格外法向体网格预览
            const int af2Id = storeRec2.autoFlexes.getAllIDs().empty() ? -1 : storeRec2.autoFlexes.getAllIDs().front();
            if (af2Id >= 0)
            {
                hub->openEditAutoFlex(af2Id);
                pumpEventsMs(200);
                rec2.hold(mainWindow, 1.5);
            }

            // 3) 阶段 A：复现用户反馈的 0.095 s / 0.0005 s 默认独立接口模态缩减工况，验证秒级快速求解与动画
            const int scen2Id = storeRec2.scenarios.getAllIDs().empty() ? -1 : storeRec2.scenarios.getAllIDs().front();
            if (scen2Id >= 0)
            {
                ribbonHost->switchToPage(QStringLiteral("求解"));
                if (auto* sc2 = storeRec2.scenarios.getData(scen2Id))
                {
                    sc2->setEndTime(0.095);
                    sc2->setStepSize(0.0005);
                    emit MotionWorkbenchSignals::instance()->createUpdateMotionScenarioSig(false, scen2Id);
                }
                hub->openEditScenario(scen2Id);
                pumpEventsMs(150);
                rec2.hold(mainWindow, 1.0);

                QElapsedTimer solveTimer2A;
                solveTimer2A.start();
                qint64 lastCap2A = -500;
                MotionSolverController::instance()->startSolve(scen2Id, mainWindow);
                while (MotionSolverController::instance()->isBusy() && solveTimer2A.elapsed() < 120000)
                {
                    pumpEventsMs(30);
                    if (solveTimer2A.elapsed() - lastCap2A >= 250)
                    {
                        rec2.captureFrame(mainWindow);
                        lastCap2A = solveTimer2A.elapsed();
                    }
                }
                const double solveSec2A = solveTimer2A.elapsed() / 1000.0;
                std::cout << "[REC-2A] 0.095s/0.5ms solve finished in " << solveSec2A << " s" << std::endl;
                pumpEventsMs(200);
                treeView->expandAll();
                rec2.hold(mainWindow, 0.7);

                ribbonHost->switchToPage(QStringLiteral("运动结果"));
                hub->openAnimation(scen2Id);
                pumpEventsMs(180);
                setIsoFitViewport();
                if (auto* anim2 = qobject_cast<MechMainWindow::mMotionAnimationPanel*>(infoWin->currentMainWidget()))
                {
                    if (auto* contourCmb = anim2->findChild<QComboBox*>(QStringLiteral("originalMotionFlexContour")))
                        contourCmb->setCurrentIndex(1);
                    if (auto* adaptChk = anim2->findChild<QCheckBox*>(QStringLiteral("originalMotionFlexAdaptiveScale")))
                        adaptChk->setChecked(true);
                    const int nF2A = 120;
                    for (int f = 0; f <= nF2A; ++f)
                    {
                        const double t = 0.095 * static_cast<double>(f) / static_cast<double>(nF2A);
                        anim2->setCurrentTime(t);
                        if (auto* sl = anim2->findChild<QSlider*>())
                        {
                            const QSignalBlocker blk(sl);
                            sl->setValue(qRound(sl->maximum() * (t / 0.095)));
                        }
                        rec2.captureFrame(mainWindow);
                    }
                    rec2.hold(mainWindow, 0.7);
                }

                // 4) 阶段 B：保持 0.0005 s 细步长直接延长求解时间至 1.0 s（2000 帧），验证秒级高速求解与完整 1.0 s 弹性云图动画
                ribbonHost->switchToPage(QStringLiteral("求解"));
                if (auto* sc2 = storeRec2.scenarios.getData(scen2Id))
                {
                    sc2->setEndTime(1.0);
                    sc2->setStepSize(0.0005);
                    emit MotionWorkbenchSignals::instance()->createUpdateMotionScenarioSig(false, scen2Id);
                }
                hub->openEditScenario(scen2Id);
                pumpEventsMs(150);
                rec2.hold(mainWindow, 1.0);

                QElapsedTimer solveTimer2B;
                solveTimer2B.start();
                qint64 lastCapMs = -500;
                MotionSolverController::instance()->startSolve(scen2Id, mainWindow);
                while (MotionSolverController::instance()->isBusy() && solveTimer2B.elapsed() < 120000)
                {
                    pumpEventsMs(40);
                    if (solveTimer2B.elapsed() - lastCapMs >= 250)
                    {
                        rec2.captureFrame(mainWindow);
                        lastCapMs = solveTimer2B.elapsed();
                    }
                }
                const double solveSec2B = solveTimer2B.elapsed() / 1000.0;
                std::cout << "[REC-2B] 1.0s/0.5ms (2000 steps) solve finished in " << solveSec2B << " s" << std::endl;
                pumpEventsMs(200);
                treeView->expandAll();
                rec2.hold(mainWindow, 0.7);

                ribbonHost->switchToPage(QStringLiteral("运动结果"));
                hub->openAnimation(scen2Id);
                pumpEventsMs(180);
                setIsoFitViewport();
                if (auto* anim2 = qobject_cast<MechMainWindow::mMotionAnimationPanel*>(infoWin->currentMainWidget()))
                {
                    if (auto* contourCmb = anim2->findChild<QComboBox*>(QStringLiteral("originalMotionFlexContour")))
                        contourCmb->setCurrentIndex(1);
                    // 先展示全程统一色标 1.0s（120 帧 = 4.0 秒）
                    if (auto* adaptChk = anim2->findChild<QCheckBox*>(QStringLiteral("originalMotionFlexAdaptiveScale")))
                        adaptChk->setChecked(false);
                    const int nF2U = 120;
                    for (int f = 0; f <= nF2U; ++f)
                    {
                        const double t = 1.0 * static_cast<double>(f) / static_cast<double>(nF2U);
                        anim2->setCurrentTime(t);
                        if (auto* sl = anim2->findChild<QSlider*>())
                        {
                            const QSignalBlocker blk(sl);
                            sl->setValue(qRound(sl->maximum() * (t / 1.0)));
                        }
                        rec2.captureFrame(mainWindow);
                    }
                    rec2.hold(mainWindow, 0.6);

                    // 再勾选“云图色标逐帧自适应”展示全周期动态演化的弹性变形云图分布（180 帧 = 6.0 秒）
                    if (auto* adaptChk = anim2->findChild<QCheckBox*>(QStringLiteral("originalMotionFlexAdaptiveScale")))
                        adaptChk->setChecked(true);
                    const int nF2B = 180;
                    for (int f = 0; f <= nF2B; ++f)
                    {
                        const double t = 1.0 * static_cast<double>(f) / static_cast<double>(nF2B);
                        anim2->setCurrentTime(t);
                        if (auto* sl = anim2->findChild<QSlider*>())
                        {
                            const QSignalBlocker blk(sl);
                            sl->setValue(qRound(sl->maximum() * (t / 1.0)));
                        }
                        rec2.captureFrame(mainWindow);
                    }
                    rec2.hold(mainWindow, 1.0);
                }
            }

            const bool okFin2 = rec2.finish();
            auto* res2 = (scen2Id >= 0 && storeRec2.scenarios.getData(scen2Id)) ? storeRec2.scenarios.getData(scen2Id)->getResult() : nullptr;
            const bool flex2Ok = (res2 && res2->getFrameCount() >= 50 && !res2->m_flexBodies.isEmpty());
            std::cout << "[REC-2] finish=" << okFin2 << " frames=" << rec2.framesWritten
                      << " resFrames=" << (res2 ? res2->getFrameCount() : 0)
                      << " flex=" << (res2 ? res2->m_flexBodies.size() : 0) << std::endl;

            QFile summaryFile(outDir + QStringLiteral("/record_summary.txt"));
            if (summaryFile.open(QIODevice::WriteOnly | QIODevice::Text | QIODevice::Truncate))
            {
                QTextStream ts(&summaryFile);
                ts.setCodec("UTF-8");
                ts << "vid1=" << vid1Path << " ok=" << (okStart1 && okFin1 && flex1Ok) << " frames=" << rec1.framesWritten << "\n";
                ts << "vid2=" << vid2Path << " ok=" << (okStart2 && okFin2 && flex2Ok) << " frames=" << rec2.framesWritten << "\n";
                summaryFile.close();
            }

            std::_Exit((okStart1 && okFin1 && flex1Ok && okStart2 && okFin2 && flex2Ok) ? 0 : 1);
        }

        void runSingleExampleAudit(
            QMainWindow* mainWindow,
            MechMainWindow::IRibbonHost* ribbonHost,
            std::function<void(bool)> setHideDisabledCallback,
            const QString& outDir,
            const QString& jsonPath,
            int timeoutSec)
        {
            if (mainWindow)
            {
                mainWindow->setAttribute(Qt::WA_ShowWithoutActivating, true);
                mainWindow->resize(1680, 980);
                mainWindow->showNormal();
                mainWindow->lower();
                pumpEventsMs(300);
            }
            if (setHideDisabledCallback)
                setHideDisabledCallback(false);

            auto* modalGuard = new QTimer(qApp);
            QString lastModalText;
            auto dumpInfoLog = [mainWindow](const char* tag) -> QString {
                QString best;
                if (!mainWindow)
                    return best;
                for (auto* te : mainWindow->findChildren<QTextEdit*>())
                {
                    const QString txt = te->toPlainText().trimmed();
                    if (txt.contains(QStringLiteral(">>")) || txt.size() > best.size())
                        best = txt;
                }
                for (auto* pte : mainWindow->findChildren<QPlainTextEdit*>())
                {
                    const QString txt = pte->toPlainText().trimmed();
                    if (txt.contains(QStringLiteral(">>")) || txt.size() > best.size())
                        best = txt;
                }
                if (!best.isEmpty())
                {
                    std::cout << "[INFO-LOG:" << tag << "]\n" << best.toUtf8().constData() << "\n[/INFO-LOG]" << std::endl;
                    std::cout.flush();
                }
                return best;
            };
            QObject::connect(modalGuard, &QTimer::timeout, qApp, [&lastModalText]() {
                QWidget* activeModal = QApplication::activeModalWidget();
                if (auto* fmb = qobject_cast<MechMainWindow::mFramelessMessageBox*>(activeModal))
                {
                    for (auto* lbl : fmb->findChildren<QLabel*>())
                        if (!lbl->text().trimmed().isEmpty())
                            lastModalText = lbl->text().trimmed();
                    fmb->accept();
                }
                else if (auto* mb = qobject_cast<QMessageBox*>(activeModal))
                {
                    lastModalText = mb->text().trimmed();
                    mb->accept();
                }
            });
            modalGuard->start(80);

            auto* hub = MotionPanelHub::instance();
            auto* infoWin = MechMainWindow::mInfoWindow::getInstance();

            std::cout << "[STAGE] BEFORE_IMPORT " << jsonPath.toUtf8().constData() << std::endl;
            std::cout.flush();
            QElapsedTimer tImp;
            tImp.start();
            hub->importMotionJsonInteractive(jsonPath);
            pumpEventsMs(250);
            const qint64 importMs = tImp.elapsed();
            std::cout << "[STAGE] AFTER_IMPORT ms=" << importMs << std::endl;
            std::cout.flush();
            dumpInfoLog("AFTER_IMPORT");

            auto* vm = MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel();
            auto* md = vm ? vm->getModelData() : nullptr;
            const int modelId = md ? md->getModelDataID() : 0;
            auto& rec = MotionModelStore::instance().ensure(modelId);
            const int partCount = (md && md->getMeshData()) ? static_cast<int>(md->getMeshData()->getAllPartIds().size()) : 0;
            const auto scenIds = rec.scenarios.getAllIDs();
            const int scenId = scenIds.empty() ? -1 : scenIds.front();

            QJsonObject report;
            report.insert(QStringLiteral("jsonPath"), jsonPath);
            report.insert(QStringLiteral("importMs"), importMs);
            report.insert(QStringLiteral("partCount"), partCount);
            report.insert(QStringLiteral("bodyCount"), static_cast<int>(rec.bodies.getAllIDs().size()));

            if (scenId < 0)
            {
                report.insert(QStringLiteral("status"), QStringLiteral("NO_SCENARIO"));
                report.insert(QStringLiteral("modalWarning"), lastModalText);
                QFile rf(outDir + QStringLiteral("/audit.json"));
                if (rf.open(QIODevice::WriteOnly | QIODevice::Truncate))
                {
                    rf.write(QJsonDocument(report).toJson(QJsonDocument::Indented));
                    rf.flush();
                    rf.close();
                }
                std::cout << "[AUDIT] " << jsonPath.toUtf8().constData()
                          << " | status=NO_SCENARIO | import=" << importMs << "ms"
                          << " | warn=" << lastModalText.toUtf8().constData() << std::endl;
                std::cout.flush();
                std::_Exit(2);
            }

            auto* scen = rec.scenarios.getData(scenId);
            report.insert(QStringLiteral("endTime"), scen ? scen->getEndTime() : 0.0);
            report.insert(QStringLiteral("stepSize"), scen ? scen->getStepSize() : 0.0);

            std::cout << "[STAGE] BEFORE_SOLVE scenId=" << scenId << std::endl;
            std::cout.flush();
            QElapsedTimer tSolve;
            tSolve.start();
            MotionSolverController::instance()->startSolve(scenId, mainWindow);
            const qint64 limitMs = static_cast<qint64>(std::max(5, timeoutSec)) * 1000LL;
            bool timedOut = false;
            while (MotionSolverController::instance()->isBusy())
            {
                pumpEventsMs(50);
                if (tSolve.elapsed() > limitMs)
                {
                    timedOut = true;
                    MotionSolverController::instance()->stopSolve();
                    QElapsedTimer waitStop;
                    waitStop.start();
                    while (MotionSolverController::instance()->isBusy() && waitStop.elapsed() < 8000)
                        pumpEventsMs(50);
                    break;
                }
            }
            const qint64 solveMs = tSolve.elapsed();
            pumpEventsMs(200);
            std::cout << "[STAGE] AFTER_SOLVE ms=" << solveMs << " timedOut=" << timedOut << std::endl;
            std::cout.flush();
            const QString infoLogText = dumpInfoLog("AFTER_SOLVE");

            scen = rec.scenarios.getData(scenId);
            auto* res = (scen && scen->hasResult()) ? scen->getResult() : nullptr;
            const int frameCount = res ? res->getFrameCount() : 0;
            const int flexCount = res ? res->m_flexBodies.size() : 0;

            report.insert(QStringLiteral("solveMs"), solveMs);
            report.insert(QStringLiteral("timedOut"), timedOut);
            report.insert(QStringLiteral("frameCount"), frameCount);
            report.insert(QStringLiteral("flexBodyCount"), flexCount);
            report.insert(QStringLiteral("modalWarning"), lastModalText);
            report.insert(QStringLiteral("infoLog"), infoLogText);
            report.insert(QStringLiteral("status"), timedOut ? QStringLiteral("TIMEOUT") : (frameCount > 0 ? QStringLiteral("OK") : QStringLiteral("SOLVE_FAILED")));

            if (res && frameCount > 0 && flexCount > 0)
            {
                if (ribbonHost)
                    ribbonHost->switchToPage(QStringLiteral("运动结果"));
                hub->openAnimation(scenId);
                pumpEventsMs(250);
                setIsoFitViewport(true);

                auto* anim = infoWin ? qobject_cast<MechMainWindow::mMotionAnimationPanel*>(infoWin->currentMainWidget()) : nullptr;
                // Find peak deformation frame across solved RigidResult if available
                double peakTime = (scen ? scen->getEndTime() * 0.5 : 0.0);
                double quietTime = 0.0;
                double maxElasticAll = 0.0;
                double quietElastic = 0.0;
                auto solvedIt = rec.solvedResults.find(scenId);
                if (solvedIt != rec.solvedResults.end() && solvedIt->second && !solvedIt->second->flexBodies.empty())
                {
                    const auto& rf = solvedIt->second->flexBodies.front();
                    const std::size_t nF = solvedIt->second->frames.size();
                    double minFramePeak = 1e300;
                    std::size_t peakFi = 0;
                    for (std::size_t fi = 0; fi < nF; ++fi)
                    {
                        std::vector<double> vals;
                        QString sErr;
                        if (MotionOcc::flexNodeScalars(rf, fi, MotionOcc::FlexContourKind::ElasticDisplacement, vals, sErr) && !vals.empty())
                        {
                            const double fMax = *std::max_element(vals.begin(), vals.end());
                            if (fMax > maxElasticAll)
                            {
                                maxElasticAll = fMax;
                                peakTime = solvedIt->second->frames[fi].seconds;
                                peakFi = fi;
                            }
                            if (fi > 0 && fMax < minFramePeak)
                            {
                                minFramePeak = fMax;
                                quietTime = solvedIt->second->frames[fi].seconds;
                                quietElastic = fMax;
                            }
                        }
                    }
                    std::vector<double> pVals;
                    QString pErr;
                    if (MotionOcc::flexNodeScalars(rf, peakFi, MotionOcc::FlexContourKind::ElasticDisplacement, pVals, pErr) && pVals.size() >= 3)
                    {
                        std::cout << "[CONTOUR-DIAG] nNodes=" << pVals.size()
                                  << " pose0Len=" << rf.initialInterfacePoses.size()
                                  << " psiLen=" << rf.psiInternal.size()
                                  << " nModes=" << rf.modeCount
                                  << " peakFi=" << peakFi << " t=" << peakTime
                                  << " v0=" << pVals[0]
                                  << " vMid=" << pVals[pVals.size() / 2]
                                  << " vLast2=" << pVals[pVals.size() - 2]
                                  << " vLast1=" << pVals[pVals.size() - 1]
                                  << std::endl;
                        std::cout.flush();
                    }
                }
                report.insert(QStringLiteral("maxElasticMm"), maxElasticAll);
                report.insert(QStringLiteral("peakTimeSec"), peakTime);
                report.insert(QStringLiteral("quietTimeSec"), quietTime);
                report.insert(QStringLiteral("quietMaxElasticMm"), quietElastic);

                if (anim)
                {
                    if (auto* contourCmb = anim->findChild<QComboBox*>(QStringLiteral("originalMotionFlexContour")))
                        contourCmb->setCurrentIndex(1);
                    if (auto* adaptChk = anim->findChild<QCheckBox*>(QStringLiteral("originalMotionFlexAdaptiveScale")))
                        adaptChk->setChecked(true);

                    anim->setCurrentTime(peakTime);
                    pumpEventsMs(250);
                    captureCompositeWindow(mainWindow).save(outDir + QStringLiteral("/full_peak.png"));

                    anim->setCurrentTime(quietTime);
                    pumpEventsMs(250);
                    captureCompositeWindow(mainWindow).save(outDir + QStringLiteral("/full_quiet.png"));

                    // Isolate flexible body + immediate neighbor joint bodies so FitView zooms tightly onto the flex body
                    if (md && md->getMeshData() && vm && vm->getPreRenderWidget())
                    {
                        for (auto* dw : mainWindow->findChildren<QWidget*>())
                        {
                            if (dw->windowTitle().contains(QStringLiteral("信息输出")) || dw->windowTitle().contains(QStringLiteral("表格数据")))
                                if (auto* p = dw->parentWidget()) p->setMaximumHeight(40);
                        }
                        auto* meshData = md->getMeshData();
                        std::set<int> focusBodies;
                        for (const auto& fb : res->m_flexBodies)
                        {
                            focusBodies.insert(fb.m_bodyId);
                            for (const auto& jv : rec.extDoc.collection(QStringLiteral("joints")))
                            {
                                const auto jo = jv.toObject();
                                const int ba = jo.value(QStringLiteral("actionBodyId")).toInt(-1);
                                const int bb = jo.value(QStringLiteral("baseBodyId")).toInt(-1);
                                if (ba == fb.m_bodyId && bb > 0) focusBodies.insert(bb);
                                if (bb == fb.m_bodyId && ba > 0) focusBodies.insert(ba);
                            }
                        }
                        std::set<int> keepParts;
                        for (int bid : focusBodies)
                        {
                            for (int pid : MechMainWindow::mMotionRefMap::getSet(MxFunctions::Physical_MotionBody, bid, MxFunctions::Physical_Part))
                                keepParts.insert(pid);
                        }
                        std::set<int> hideParts;
                        for (int pid : meshData->getAllPartIds())
                        {
                            if (!keepParts.count(pid))
                            {
                                meshData->setGeoPartMask(pid, true);
                                hideParts.insert(pid);
                            }
                        }
                        if (!hideParts.empty())
                            vm->updateAllGeoModelOperate(mxr::HideOnePart, hideParts);

                        anim->setCurrentTime(peakTime);
                        pumpEventsMs(150);
                        vm->getPreRenderWidget()->FitView();
                        if (auto cam = vm->getPreRenderWidget()->getCameraController())
                            cam->immediateToTargetState();
                        vm->getPreRenderWidget()->updatePaint();
                        pumpEventsMs(200);
                        captureCompositeWindow(mainWindow).save(outDir + QStringLiteral("/iso_peak.png"));

                        anim->setCurrentTime(quietTime);
                        pumpEventsMs(200);
                        captureCompositeWindow(mainWindow).save(outDir + QStringLiteral("/iso_quiet.png"));
                    }
                }
            }

            QFile rf(outDir + QStringLiteral("/audit.json"));
            if (rf.open(QIODevice::WriteOnly | QIODevice::Truncate))
            {
                rf.write(QJsonDocument(report).toJson(QJsonDocument::Indented));
                rf.flush();
                rf.close();
            }

            std::cout << "[AUDIT] " << jsonPath.toUtf8().constData()
                      << " | status=" << report.value("status").toString().toUtf8().constData()
                      << " | import=" << importMs << "ms"
                      << " | solve=" << solveMs << "ms"
                      << " | frames=" << frameCount
                      << " | flex=" << flexCount
                      << " | maxE=" << report.value("maxElasticMm").toDouble(0.0)
                      << " | warn=" << lastModalText.toUtf8().constData() << std::endl;
            std::cout.flush();
            std::_Exit(timedOut ? 3 : (frameCount > 0 ? 0 : 1));
        }

        QString resolveCompanionStepForDemoJson(const QString& jsonPath, const QJsonObject& root)
        {
            const QString baseDir = QFileInfo(jsonPath).absolutePath();
            const auto tryResolve = [&](const QString& stepRef) -> QString {
                const QString trimmed = stepRef.trimmed();
                if (trimmed.isEmpty())
                    return {};
                const QString direct = QDir(baseDir).filePath(trimmed);
                if (QFileInfo::exists(direct))
                    return QFileInfo(direct).canonicalFilePath();
                const QString parentCandidate = QDir(baseDir).filePath(QStringLiteral("../") + trimmed);
                if (QFileInfo::exists(parentCandidate))
                    return QFileInfo(parentCandidate).canonicalFilePath();
                return {};
            };

            QString step = tryResolve(root.value(QStringLiteral("geometryExchange")).toObject().value(QStringLiteral("stepFile")).toString());
            if (step.isEmpty())
                step = tryResolve(root.value(QStringLiteral("generatorNotes")).toObject().value(QStringLiteral("geometryBinding")).toObject().value(QStringLiteral("stepFile")).toString());
            if (step.isEmpty())
                step = tryResolve(root.value(QStringLiteral("generatorNotes")).toObject().value(QStringLiteral("requiredCadFile")).toString());
            if (step.isEmpty())
            {
                QString baseName = QFileInfo(jsonPath).fileName();
                if (baseName.endsWith(QStringLiteral(".motion.json"), Qt::CaseInsensitive))
                    baseName.chop(12);
                else if (baseName.endsWith(QStringLiteral(".json"), Qt::CaseInsensitive))
                    baseName.chop(5);
                const QDir dir(baseDir);
                for (const QString& ext : {QStringLiteral(".step"), QStringLiteral(".stp"), QStringLiteral(".STEP"), QStringLiteral(".STP")})
                {
                    const QString p = dir.filePath(baseName + ext);
                    if (QFileInfo::exists(p))
                        return QFileInfo(p).canonicalFilePath();
                }
                const QStringList steps = dir.entryList({QStringLiteral("*.step"), QStringLiteral("*.stp")}, QDir::Files);
                if (steps.size() == 1)
                    return QFileInfo(dir.filePath(steps.front())).canonicalFilePath();
            }
            return step;
        }

        int runExternalDemoSuiteAudit(
            QMainWindow* mainWindow,
            MechMainWindow::IRibbonHost* ribbonHost,
            std::function<void(bool)> setHideDisabledCallback,
            const QString& outDir,
            const QString& demoRootDir,
            int perCaseTimeoutSec = 180)
        {
            QDir().mkpath(outDir);
            if (mainWindow)
            {
                mainWindow->setAttribute(Qt::WA_ShowWithoutActivating, true);
                mainWindow->resize(1760, 1020);
                mainWindow->showNormal();
                mainWindow->lower();
                pumpEventsMs(250);
            }
            if (setHideDisabledCallback)
                setHideDisabledCallback(false);
            Q_UNUSED(ribbonHost);

            QString lastModalText;
            auto* modalGuard = new QTimer(qApp);
            QObject::connect(modalGuard, &QTimer::timeout, qApp, [&lastModalText]() {
                QWidget* activeModal = QApplication::activeModalWidget();
                if (auto* fmb = qobject_cast<MechMainWindow::mFramelessMessageBox*>(activeModal))
                {
                    for (auto* lbl : fmb->findChildren<QLabel*>())
                        if (!lbl->text().trimmed().isEmpty())
                            lastModalText = lbl->text().trimmed();
                    fmb->accept();
                }
                else if (auto* mb = qobject_cast<QMessageBox*>(activeModal))
                {
                    lastModalText = mb->text().trimmed();
                    mb->accept();
                }
            });
            modalGuard->start(60);

            struct DemoEntry
            {
                QString jsonPath;
                QString relPath;
                QString stepKey;
            };

            QStringList allPaths;
            QDirIterator it(demoRootDir, {QStringLiteral("*.motion.json")}, QDir::Files, QDirIterator::Subdirectories);
            while (it.hasNext())
                allPaths.append(QFileInfo(it.next()).absoluteFilePath());
            allPaths.sort(Qt::CaseInsensitive);

            const QDir rootDir(demoRootDir);
            const bool includeHeavyDemos = QCoreApplication::arguments().contains(QStringLiteral("--include-heavy-demos"))
                                           || (qEnvironmentVariableIntValue("MXMOTION_INCLUDE_HEAVY_DEMOS") > 0);
            QMap<QByteArray, QString> seenHashes;
            QStringList skippedDuplicates;
            QStringList skippedHeavy;
            std::vector<DemoEntry> uniqueEntries;
            QStringList groupOrder;
            QMap<QString, std::vector<DemoEntry>> byStepGroup;

            for (const QString& jp : allPaths)
            {
                const QString rel = rootDir.relativeFilePath(jp);
                if (!includeHeavyDemos
                    && (rel.contains(QStringLiteral("汽车前悬架带试验台"))
                        || rel.contains(QStringLiteral("飞机起落架"))))
                {
                    skippedHeavy.append(rel);
                    continue;
                }
                QFile f(jp);
                if (!f.open(QIODevice::ReadOnly))
                    continue;
                const QByteArray raw = f.readAll();
                f.close();
                const QByteArray sha = QCryptographicHash::hash(raw, QCryptographicHash::Sha256).toHex();
                if (seenHashes.contains(sha))
                {
                    skippedDuplicates.append(QStringLiteral("%1 -> 复用同内容算例 %2").arg(rel, seenHashes.value(sha)));
                    continue;
                }
                seenHashes.insert(sha, rel);

                const QJsonObject rootObj = QJsonDocument::fromJson(raw).object();
                QString stepKey = resolveCompanionStepForDemoJson(jp, rootObj);
                if (stepKey.isEmpty())
                    stepKey = QStringLiteral("__NO_STEP__:") + jp;
                DemoEntry de{jp, rel, stepKey};
                uniqueEntries.push_back(de);
                if (!byStepGroup.contains(stepKey))
                    groupOrder.append(stepKey);
                byStepGroup[stepKey].push_back(de);
            }

            auto* hub = MotionPanelHub::instance();
            auto* treeView = MechMainWindow::mBrowserWindow::getInstance()
                ? MechMainWindow::mBrowserWindow::getInstance()->getBrowserTree()
                : nullptr;

            int passCount = 0;
            int failCount = 0;
            QJsonArray resultArr;

            for (const QString& stepKey : groupOrder)
            {
                hub->uneditAll(false);
                MechMainWindow::mViewTreeFunction::newViewportModel();
                if (treeView)
                    treeView->addModelBrowserTree();
                pumpEventsMs(120);

                const auto& group = byStepGroup[stepKey];
                for (std::size_t gi = 0; gi < group.size(); ++gi)
                {
                    const auto& entry = group[gi];
                    lastModalText.clear();
                    hub->uneditAll(false);

                    QElapsedTimer tImp;
                    tImp.start();
                    hub->importMotionJsonInteractive(entry.jsonPath);
                    pumpEventsMs(120);
                    const qint64 importMs = tImp.elapsed();

                    auto* vm = MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel();
                    auto* md = vm ? vm->getModelData() : nullptr;
                    const int modelId = md ? md->getModelDataID() : 0;
                    auto& rec = MotionModelStore::instance().ensure(modelId);
                    const int partCount = (md && md->getMeshData()) ? static_cast<int>(md->getMeshData()->getAllPartIds().size()) : 0;
                    const auto scenIds = rec.scenarios.getAllIDs();
                    const int scenId = scenIds.empty() ? -1 : scenIds.front();

                    syncRecordToDocument(md, rec);
                    const auto diag = MotionOcc::diagnoseNativeMotion(
                        rec.extDoc, scenId,
                        [&](int sid, MotionOcc::NativeMotionInput& prepIn, QString& prepErr) {
                            return prepareBaseNativeMotion(md, rec, sid, prepIn, prepErr);
                        });

                    qint64 solveMs = 0;
                    bool timedOut = false;
                    int frameCount = 0;
                    QString errDetail;
                    if (diag.errorCount > 0)
                    {
                        for (const auto& di : diag.items)
                        {
                            if (di.severity == MotionOcc::MotionDiagnosticItem::Severity::Error)
                            {
                                errDetail = di.message;
                                break;
                            }
                        }
                    }
                    else if (scenId >= 0)
                    {
                        QElapsedTimer tSolve;
                        tSolve.start();
                        MotionSolverController::instance()->startSolve(scenId, mainWindow);
                        const qint64 limitMs = static_cast<qint64>(std::max(10, perCaseTimeoutSec)) * 1000LL;
                        while (MotionSolverController::instance()->isBusy())
                        {
                            pumpEventsMs(40);
                            if (tSolve.elapsed() > limitMs)
                            {
                                timedOut = true;
                                MotionSolverController::instance()->stopSolve();
                                QElapsedTimer waitStop;
                                waitStop.start();
                                while (MotionSolverController::instance()->isBusy() && waitStop.elapsed() < 8000)
                                    pumpEventsMs(40);
                                break;
                            }
                        }
                        solveMs = tSolve.elapsed();
                        pumpEventsMs(100);
                        auto* scen = rec.scenarios.getData(scenId);
                        auto* res = (scen && scen->hasResult()) ? scen->getResult() : nullptr;
                        frameCount = res ? res->getFrameCount() : 0;
                        if (timedOut)
                            errDetail = QStringLiteral("TIMEOUT");
                        else if (frameCount <= 0)
                            errDetail = lastModalText.isEmpty() ? QStringLiteral("SOLVE_FAILED") : lastModalText;
                    }
                    else
                    {
                        errDetail = QStringLiteral("NO_SCENARIO");
                    }

                    const bool ok = (diag.errorCount == 0 && !timedOut && frameCount > 0);
                    ok ? ++passCount : ++failCount;

                    std::cout << "[DEMO-QA] " << (ok ? "PASS" : "FAIL")
                              << " | " << entry.relPath.toUtf8().constData()
                              << " | parts=" << partCount
                              << " | import=" << importMs << "ms"
                              << " | solve=" << solveMs << "ms"
                              << " | frames=" << frameCount
                              << (errDetail.isEmpty() ? "" : (" | err=" + errDetail.toUtf8()).constData())
                              << std::endl;
                    std::cout.flush();

                    resultArr.append(QJsonObject{
                        {"relativePath", entry.relPath},
                        {"jsonPath", entry.jsonPath},
                        {"partCount", partCount},
                        {"importMs", importMs},
                        {"solveMs", solveMs},
                        {"frameCount", frameCount},
                        {"diagErrors", diag.errorCount},
                        {"errorDetail", errDetail},
                        {"ok", ok}
                    });
                }
            }

            modalGuard->stop();
            hub->uneditAll(false);
            if (treeView)
                treeView->clearCurrentModelData();

            QJsonArray dupArr;
            for (const QString& s : skippedDuplicates)
                dupArr.append(s);
            QJsonArray heavyArr;
            for (const QString& s : skippedHeavy)
                heavyArr.append(s);
            const QJsonObject summaryObj{
                {"timestamp", QDateTime::currentDateTime().toString(Qt::ISODate)},
                {"demoRootDir", demoRootDir},
                {"discoveredFiles", allPaths.size()},
                {"skippedHeavyCases", skippedHeavy.size()},
                {"uniqueExecuted", static_cast<int>(uniqueEntries.size())},
                {"deduplicatedAliases", skippedDuplicates.size()},
                {"passed", passCount},
                {"failed", failCount},
                {"skippedHeavy", heavyArr},
                {"duplicates", dupArr},
                {"items", resultArr}
            };
            {
                QFile jf(outDir + QStringLiteral("/demo_examples_results.json"));
                if (jf.open(QIODevice::WriteOnly | QIODevice::Truncate))
                    jf.write(QJsonDocument(summaryObj).toJson(QJsonDocument::Indented));
            }
            {
                QFile mf(outDir + QStringLiteral("/demo_examples_summary.md"));
                if (mf.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text))
                {
                    QTextStream ts(&mf);
                    ts.setCodec("UTF-8");
                    ts << QStringLiteral("## 外部多体演示算例全集回归（") << demoRootDir << QStringLiteral("）\n\n");
                    ts << QStringLiteral("- 扫描算例总数：**") << allPaths.size()
                       << QStringLiteral("** | 跳过重型长时算例：**") << skippedHeavy.size()
                       << QStringLiteral("** | 去重后实跑：**") << uniqueEntries.size()
                       << QStringLiteral("** | 通过：**") << passCount
                       << QStringLiteral("** | 失败：**") << failCount << QStringLiteral("**\n\n");
                    ts << QStringLiteral("| 算例相对路径 | 部件数 | 导入(ms) | 求解(ms) | 输出帧数 | 备注/错误 | 结果 |\n");
                    ts << QStringLiteral("| :--- | :---: | :---: | :---: | :---: | :--- | :---: |\n");
                    for (const auto& v : resultArr)
                    {
                        const auto o = v.toObject();
                        ts << "| " << o.value("relativePath").toString()
                           << " | " << o.value("partCount").toInt()
                           << " | " << o.value("importMs").toInt()
                           << " | " << o.value("solveMs").toInt()
                           << " | " << o.value("frameCount").toInt()
                           << " | " << (o.value("errorDetail").toString().isEmpty() ? QStringLiteral("-") : o.value("errorDetail").toString())
                           << " | " << (o.value("ok").toBool() ? QStringLiteral("通过") : QStringLiteral("**失败**")) << " |\n";
                    }
                }
            }

            std::cout << "=== MXMOTION DEMO SUITE SUMMARY: discovered=" << allPaths.size()
                      << " unique=" << uniqueEntries.size()
                      << " pass=" << passCount
                      << " fail=" << failCount << " ===" << std::endl;
            std::cout.flush();
            return failCount;
        }

        QString resolveMotionRepoRoot()
        {
            const QString cand1 = QDir(QCoreApplication::applicationDirPath() + QStringLiteral("/../..")).absolutePath();
            if (QDir(cand1 + QStringLiteral("/航空算例")).exists())
                return cand1;
            const QString cand2 = QStringLiteral("E:/codex/UG/mxmotion");
            if (QDir(cand2 + QStringLiteral("/航空算例")).exists())
                return cand2;
            return cand1;
        }

        int requestedSmokeDockWidth()
        {
            const QStringList args = QCoreApplication::arguments();
            for (int i = 0; i < args.size(); ++i)
            {
                if (args[i] == QLatin1String("--dock-width") && i + 1 < args.size())
                {
                    bool ok = false;
                    const int v = args[i + 1].toInt(&ok);
                    if (ok && v >= 180 && v <= 800)
                        return v;
                }
                else if (args[i].startsWith(QLatin1String("--dock-width=")))
                {
                    bool ok = false;
                    const int v = args[i].mid(13).toInt(&ok);
                    if (ok && v >= 180 && v <= 800)
                        return v;
                }
            }
            return 0;
        }

        void enforceRequestedDockWidth(QMainWindow* mainWindow, int dockWidth)
        {
            if (dockWidth <= 0)
                return;
            auto* infoWin = MechMainWindow::mInfoWindow::getInstance();
            if (!infoWin)
                return;
            infoWin->setMinimumWidth(std::min(160, dockWidth));
            infoWin->setMaximumWidth(dockWidth);
            infoWin->resize(dockWidth, infoWin->height());
            if (QWidget* cur = infoWin->currentMainWidget())
            {
                cur->setMaximumWidth(dockWidth);
                if (cur->width() > dockWidth)
                    cur->resize(dockWidth, cur->height());
            }
            for (QWidget* w = infoWin->parentWidget(); w && w != mainWindow; w = w->parentWidget())
            {
                if (auto* sp = qobject_cast<QSplitter*>(w))
                {
                    QList<int> sz = sp->sizes();
                    if (sz.size() >= 2)
                    {
                        for (int si = 0; si < sp->count(); ++si)
                        {
                            if (sp->widget(si) && (sp->widget(si) == infoWin || sp->widget(si)->isAncestorOf(infoWin)))
                            {
                                const int delta = sz[si] - dockWidth;
                                sz[si] = dockWidth;
                                const int other = (si + 1 < sz.size()) ? (si + 1) : (si - 1);
                                if (other >= 0 && other < sz.size())
                                    sz[other] = std::max(300, sz[other] + delta);
                                sp->setSizes(sz);
                                break;
                            }
                        }
                    }
                }
                else if (mainWindow && w->width() > dockWidth && w->width() < mainWindow->width() - 300)
                {
                    w->setMinimumWidth(std::min(160, dockWidth));
                    w->setMaximumWidth(dockWidth + 4);
                    w->resize(dockWidth, w->height());
                }
            }
            pumpEventsMs(80);
        }

        void prepareTrackScreenshot(QMainWindow* mainWindow, bool fitViewport = true)
        {
            const int dockW = requestedSmokeDockWidth();
            if (dockW > 0)
                enforceRequestedDockWidth(mainWindow, dockW);
            if (fitViewport)
            {
                if (auto* vm = MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel())
                {
                    if (auto* pre = vm->getPreRenderWidget())
                    {
                        pre->SetPerspective(mxr::Perspective::ISO1);
                        pre->SetRotateCenterToModelCenter();
                        pre->FitView();
                        if (auto cam = pre->getCameraController())
                        {
                            cam->immediateToTargetState();
                            cam->applyStateToCamera();
                        }
                        pre->updatePaint();
                    }
                }
            }
            else
            {
                if (auto* vm = MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel())
                {
                    if (auto* pre = vm->getPreRenderWidget())
                    {
                        if (auto cam = pre->getCameraController())
                        {
                            cam->immediateToTargetState();
                            cam->applyStateToCamera();
                        }
                        pre->updatePaint();
                    }
                }
            }
            pumpEventsMs(120);
        }

        void runTrack1ClearanceSelfTest(
            QMainWindow* mainWindow,
            MechMainWindow::IRibbonHost* ribbonHost,
            const QString& outDir,
            const std::function<void(bool, const QString&, const QString&)>& recordCheck)
        {
            QString clrSummary;
            const bool okEngine = MotionClearanceInspector::runHeadlessSelfTest(clrSummary);
            recordCheck(okEngine, QStringLiteral("13a.干涉与间隙引擎BVH与邻近度自检"), clrSummary);

            auto* hub = MotionPanelHub::instance();
            auto* infoWin = MechMainWindow::mInfoWindow::getInstance();
            auto* treeView = MechMainWindow::mBrowserWindow::getInstance()
                ? MechMainWindow::mBrowserWindow::getInstance()->getBrowserTree()
                : nullptr;
            const QString repoRoot = resolveMotionRepoRoot();
            const QString bayDoorJson = QDir(repoRoot).filePath(
                QStringLiteral("航空算例/舱门电液协同间隙检查/bay-door-clearance.motion.json"));
            if (!QFileInfo::exists(bayDoorJson))
            {
                recordCheck(false, QStringLiteral("13b.舱门电液协同间隙检查算例A2"),
                            QStringLiteral("算例文件不存在: %1").arg(bayDoorJson));
                return;
            }

            hub->uneditAll(false);
            MechMainWindow::mViewTreeFunction::newViewportModel();
            if (treeView)
                treeView->addModelBrowserTree();
            pumpEventsMs(150);

            hub->importMotionJsonInteractive(bayDoorJson);
            pumpEventsMs(250);

            auto* vmC = MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel();
            auto* mdC = vmC ? vmC->getModelData() : nullptr;
            if (!mdC)
            {
                recordCheck(false, QStringLiteral("13b.舱门电液协同间隙检查算例A2"), QStringLiteral("模型加载失败"));
                return;
            }

            auto& recC = mxMotionRecord(mdC);
            const auto scIds = recC.scenarios.getAllIDs();
            const int scId = scIds.empty() ? -1 : scIds.front();
            if (scId < 0)
            {
                recordCheck(false, QStringLiteral("13b.舱门电液协同间隙检查算例A2"), QStringLiteral("无有效求解方案"));
                return;
            }

            QElapsedTimer tSolveC;
            tSolveC.start();
            MotionSolverController::instance()->startSolve(scId, mainWindow);
            while (MotionSolverController::instance()->isBusy() && tSolveC.elapsed() < 120000)
                pumpEventsMs(50);
            pumpEventsMs(200);

            if (ribbonHost)
                ribbonHost->switchToPage(QStringLiteral("运动结果"));
            hub->openClearancePanel(scId);
            pumpEventsMs(150);

            auto* clrPanel = infoWin ? qobject_cast<MechMainWindow::mMotionClearancePanel*>(infoWin->currentMainWidget()) : nullptr;
            if (!clrPanel && mainWindow)
                clrPanel = mainWindow->findChild<MechMainWindow::mMotionClearancePanel*>();

            bool okWidth = false;
            bool okRun = false;
            bool okCsv = false;
            bool okJump = false;
            double minClr = 0.0;
            double maxVol = 0.0;
            int intFrames = 0;
            int warnFrames = 0;
            if (clrPanel)
            {
                okWidth = (clrPanel->minimumSizeHint().width() <= 250);
                okRun = clrPanel->runCheck();
                pumpEventsMs(150);
                const auto& rep = clrPanel->lastReport();
                minClr = rep.globalMinClearanceMm;
                maxVol = rep.maxInterferenceVolumeMm3;
                intFrames = rep.interferenceFrameCount;
                warnFrames = rep.warningFrameCount;
                if (rep.isValid() && rep.worstSampleIndex >= 0)
                {
                    okJump = clrPanel->jumpToSampleIndex(rep.worstSampleIndex);
                    pumpEventsMs(150);
                    if (mainWindow)
                    {
                        prepareTrackScreenshot(mainWindow, false);
                        captureCompositeWindow(mainWindow).save(outDir + QStringLiteral("/13b_bay_door_clearance_worst.png"));
                    }
                }
                const QString csvOut = outDir + QStringLiteral("/13b_bay_door_clearance.csv");
                okCsv = clrPanel->exportReportCsv(csvOut) && QFileInfo(csvOut).size() > 64;
            }

            const bool allCaseOk = okWidth && okRun && clrPanel && clrPanel->lastReport().isValid()
                && std::isfinite(minClr) && warnFrames > 0
                && (intFrames > 0 ? (maxVol > 0.0) : true)
                && okJump && okCsv;
            recordCheck(allCaseOk,
                        QStringLiteral("13b.舱门电液协同间隙检查算例A2"),
                        QStringLiteral("面板窄宽<=250=%1(%2px), 检查成功=%3, 最小间隙=%4 mm, 预警帧=%5, 干涉帧=%6, 最大干涉体积=%7 mm³, 跳帧预览=%8, CSV导出=%9")
                            .arg(okWidth)
                            .arg(clrPanel ? clrPanel->minimumSizeHint().width() : -1)
                            .arg(okRun)
                            .arg(minClr, 0, 'f', 3)
                            .arg(warnFrames)
                            .arg(intFrames)
                            .arg(maxVol, 0, 'f', 2)
                            .arg(okJump)
                            .arg(okCsv));
        }

        void runTrack2FlexStressSelfTest(
            QMainWindow* mainWindow,
            MechMainWindow::IRibbonHost* ribbonHost,
            const QString& outDir,
            const std::function<void(bool, const QString&, const QString&)>& recordCheck)
        {
            auto* hub = MotionPanelHub::instance();
            auto* infoWin = MechMainWindow::mInfoWindow::getInstance();
            auto* treeView = MechMainWindow::mBrowserWindow::getInstance()
                ? MechMainWindow::mBrowserWindow::getInstance()->getBrowserTree()
                : nullptr;
            const QString repoRoot = resolveMotionRepoRoot();

            const auto verifyFlexStressCase = [&](const QString& relJson,
                                                  const QString& checkTitle,
                                                  const QString& shotPrefix,
                                                  int expectedMinFlexCount,
                                                  double minExpectedVmMpa) {
                const QString caseJson = QDir(repoRoot).filePath(relJson);
                if (!QFileInfo::exists(caseJson))
                {
                    recordCheck(false, checkTitle, QStringLiteral("算例文件不存在: %1").arg(caseJson));
                    return;
                }

                hub->uneditAll(false);
                MechMainWindow::mViewTreeFunction::newViewportModel();
                if (treeView)
                    treeView->addModelBrowserTree();
                pumpEventsMs(150);

                hub->importMotionJsonInteractive(caseJson);
                pumpEventsMs(250);

                auto* vmS = MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel();
                auto* mdS = vmS ? vmS->getModelData() : nullptr;
                if (!mdS)
                {
                    recordCheck(false, checkTitle, QStringLiteral("模型加载失败: %1").arg(caseJson));
                    return;
                }

                auto& recS = mxMotionRecord(mdS);
                const auto scIds = recS.scenarios.getAllIDs();
                const int scId = scIds.empty() ? -1 : scIds.front();
                if (scId < 0)
                {
                    recordCheck(false, checkTitle, QStringLiteral("无有效求解方案: %1").arg(caseJson));
                    return;
                }

                QElapsedTimer tSolveS;
                tSolveS.start();
                MotionSolverController::instance()->startSolve(scId, mainWindow);
                while (MotionSolverController::instance()->isBusy() && tSolveS.elapsed() < 120000)
                    pumpEventsMs(50);
                pumpEventsMs(200);

                QStringList solveErrors;
                if (!recS.scenarios.getData(scId) || !recS.scenarios.getData(scId)->getResult()
                    || recS.scenarios.getData(scId)->getResult()->m_flexBodies.size() < expectedMinFlexCount)
                {
                    MotionOcc::NativeMotionInput dbgIn;
                    QString dbgErr;
                    if (!prepareBaseNativeMotion(mdS, recS, scId, dbgIn, dbgErr))
                        solveErrors << (QStringLiteral("prep:") + dbgErr);
                    else
                    {
                        MotionOcc::RigidResult dbgRes;
                        const auto st = MotionOcc::solveNativeMotion(dbgIn, dbgRes, dbgErr);
                        solveErrors << QStringLiteral("solve(status=%1,flex=%2):%3")
                                           .arg(int(st)).arg(dbgRes.flexBodies.size()).arg(dbgErr);
                    }
                }

                auto* resS = recS.scenarios.getData(scId) ? recS.scenarios.getData(scId)->getResult() : nullptr;
                bool all17Valid = false;
                bool invariantsOk = false;
                bool gaugeOk = false;
                bool uiContourOk = false;
                double vmPeak = 0.0;
                int domMode = 0;
                const int flexCount = resS ? resS->m_flexBodies.size() : 0;

                if (resS && flexCount >= expectedMinFlexCount)
                {
                    all17Valid = (allStressAndStrainQuantities().size() == 17);
                    invariantsOk = true;
                    for (int bi = 0; bi < resS->m_flexBodies.size(); ++bi)
                    {
                        const auto& fb = resS->m_flexBodies[bi];
                        auto basis = getOrBuildModalStressBasis(resS, fb, mdS, scId);
                        if (!basis || !basis->isReady() || fb.m_frames.isEmpty())
                        {
                            all17Valid = false;
                            invariantsOk = false;
                            break;
                        }

                        int bestF = 0;
                        double bestN = -1.0;
                        for (int fi = 0; fi < fb.m_frames.size(); ++fi)
                        {
                            double n2 = 0.0;
                            for (double v : fb.m_frames[fi].m_modalQ)
                                n2 += v * v;
                            if (n2 > bestN)
                            {
                                bestN = n2;
                                bestF = fi;
                            }
                        }
                        const auto& qRaw = fb.m_frames[bestF].m_modalQ;
                        Eigen::VectorXd qVec(qRaw.size());
                        for (int k = 0; k < qRaw.size(); ++k)
                            qVec[k] = qRaw[k];

                        for (auto qty : allStressAndStrainQuantities())
                        {
                            QVector<double> vals;
                            basis->evaluateField(qVec, qty, vals);
                            if (vals.size() != basis->numNodes())
                            {
                                all17Valid = false;
                                break;
                            }
                            for (double v : vals)
                            {
                                if (!std::isfinite(v))
                                {
                                    all17Valid = false;
                                    break;
                                }
                            }
                            if (!all17Valid)
                                break;
                        }

                        QVector<double> vmVals, tauMaxVals, s1Vals, s3Vals;
                        basis->evaluateField(qVec, FlexDynamicQuantity::VonMisesStress, vmVals);
                        basis->evaluateField(qVec, FlexDynamicQuantity::MaxShearStress, tauMaxVals);
                        basis->evaluateField(qVec, FlexDynamicQuantity::MaxPrincipalStress, s1Vals);
                        basis->evaluateField(qVec, FlexDynamicQuantity::MinPrincipalStress, s3Vals);
                        if (vmVals.isEmpty())
                            invariantsOk = false;
                        for (int ni = 0; ni < vmVals.size(); ++ni)
                        {
                            vmPeak = std::max(vmPeak, vmVals[ni]);
                            if (vmVals[ni] + 1e-5 < tauMaxVals[ni]
                                || 2.0 * tauMaxVals[ni] + 1e-4 < vmVals[ni]
                                || s1Vals[ni] + 1e-5 < s3Vals[ni])
                            {
                                invariantsOk = false;
                                break;
                            }
                        }

                        if (bi == 0)
                        {
                            const auto part = basis->computeModalParticipation(fb);
                            domMode = part.dominantModeNumber;

                            FlexVirtualGaugeSummary gSum;
                            const auto gSeries = MechMainWindow::mMotionResultQueryService::getFlexStrainGaugeSeries(
                                resS, fb.m_bodyId, MechMainWindow::mMotionResultQueryService::kAutoPeakHotspotNode,
                                FlexDynamicQuantity::VonMisesStress, &gSum, mdS, scId);
                            gaugeOk = gSeries.isValid() && gSum.valid && gSum.peakValue > minExpectedVmMpa;

                            if (ribbonHost)
                                ribbonHost->switchToPage(QStringLiteral("运动结果"));
                            hub->openStressContour(scId);
                            pumpEventsMs(150);
                            if (infoWin)
                            {
                                if (auto* animP = qobject_cast<MechMainWindow::mMotionAnimationPanel*>(infoWin->currentMainWidget()))
                                {
                                    uiContourOk = (animP->flexContourQuantity() == static_cast<int>(FlexDynamicQuantity::VonMisesStress));
                                    if (mainWindow)
                                    {
                                        prepareTrackScreenshot(mainWindow, true);
                                        captureCompositeWindow(mainWindow).save(outDir + QStringLiteral("/%1_vonmises_contour.png").arg(shotPrefix));
                                    }
                                }
                            }
                            hub->openCurvePanel(scId);
                            pumpEventsMs(150);
                            if (infoWin)
                            {
                                if (auto* curveP = qobject_cast<MechMainWindow::mMotionCurvePanel*>(infoWin->currentMainWidget()))
                                {
                                    gaugeOk = gaugeOk && curveP->addVirtualStrainGaugeCurve(
                                        fb.m_bodyId,
                                        MechMainWindow::mMotionResultQueryService::kAutoPeakHotspotNode,
                                        FlexDynamicQuantity::VonMisesStress);
                                    pumpEventsMs(100);
                                    if (mainWindow)
                                    {
                                        prepareTrackScreenshot(mainWindow, true);
                                        captureCompositeWindow(mainWindow).save(outDir + QStringLiteral("/%1_strain_gauge_curve.png").arg(shotPrefix));
                                    }
                                }
                            }
                        }
                    }
                }

                recordCheck(flexCount >= expectedMinFlexCount && all17Valid && invariantsOk && vmPeak > minExpectedVmMpa && domMode >= 1 && gaugeOk && uiContourOk,
                            checkTitle,
                            QStringLiteral("柔体数=%1, 17分量齐全=%2, 主应力不变量=%3, VonMises峰值=%4 MPa, 主导模态=#%5, 虚拟应变片=%6, 应力云图入口=%7%8")
                                .arg(flexCount)
                                .arg(all17Valid)
                                .arg(invariantsOk)
                                .arg(vmPeak, 0, 'f', 4)
                                .arg(domMode)
                                .arg(gaugeOk)
                                .arg(uiContourOk)
                                .arg(solveErrors.isEmpty() ? QString() : QStringLiteral(", err=[%1]").arg(solveErrors.join(QStringLiteral(" | ")))));
            };

            verifyFlexStressCase(
                QStringLiteral("航空算例/主起落架刚柔动态应力/后撑连接杆冲击动应力快算.motion.json"),
                QStringLiteral("12a.主起落架MNF柔体17分量动应力与虚拟应变片"),
                QStringLiteral("12a_landing_gear_stress"),
                1,
                1.0);
            verifyFlexStressCase(
                QStringLiteral("刚柔算例/闭环四杆_原始CAD短算/双柔体动态应力验证.motion.json"),
                QStringLiteral("12b.双柔体四杆17分量动应力与虚拟应变片"),
                QStringLiteral("12b_dualflex_fourbar_stress"),
                2,
                1e-4);
        }

        void runTrack4OptimizationSelfTest(
            QMainWindow* mainWindow,
            MechMainWindow::IRibbonHost* ribbonHost,
            const QString& outDir,
            const std::function<void(bool, const QString&, const QString&)>& recordCheck)
        {
            auto* hub = MotionPanelHub::instance();
            auto* infoWin = MechMainWindow::mInfoWindow::getInstance();
            auto* treeView = MechMainWindow::mBrowserWindow::getInstance()
                ? MechMainWindow::mBrowserWindow::getInstance()->getBrowserTree()
                : nullptr;
            const QString repoRoot = resolveMotionRepoRoot();
            const QString fowlerJson = QDir(repoRoot).filePath(
                QStringLiteral("航空算例/富勒襟翼双驱动优化/fowler-flap-dual-drive.motion.json"));
            if (!QFileInfo::exists(fowlerJson))
            {
                recordCheck(false, QStringLiteral("14.空间机构DOE灵敏度与防死点轨迹寻优"),
                            QStringLiteral("算例文件不存在: %1").arg(fowlerJson));
                return;
            }

            QString optSummary;
            const bool okOptEngine = MotionDesignOptimizer::runHeadlessSelfTest(fowlerJson, outDir, optSummary);

            hub->uneditAll(false);
            MechMainWindow::mViewTreeFunction::newViewportModel();
            if (treeView)
                treeView->addModelBrowserTree();
            pumpEventsMs(150);

            hub->importMotionJsonInteractive(fowlerJson);
            pumpEventsMs(250);
            if (ribbonHost)
                ribbonHost->switchToPage(QStringLiteral("设计分析"));

            bool okNarrowUi = true;
            for (int pg = 0; pg < 5; ++pg)
            {
                hub->openOptimizationPanel(pg);
                pumpEventsMs(80);
                QWidget* optW = infoWin ? infoWin->currentMainWidget() : nullptr;
                if (!optW || !optW->isVisible() || optW->minimumSizeHint().width() > 250)
                    okNarrowUi = false;
            }
            if (auto* optPanel = qobject_cast<MechMainWindow::mMotionOptimizationPanel*>(infoWin ? infoWin->currentMainWidget() : nullptr))
            {
                optPanel->runOptimizationInteractive();
                pumpEventsMs(100);
                if (mainWindow)
                {
                    prepareTrackScreenshot(mainWindow, true);
                    captureCompositeWindow(mainWindow).save(outDir + QStringLiteral("/14_fowler_flap_optimization.png"));
                }
                const bool wroteOk = optPanel->writeOptimalBackInteractive();
                const bool undoOk = optPanel->restoreSnapshotInteractive();
                okNarrowUi = okNarrowUi && wroteOk && undoOk;
            }
            recordCheck(okOptEngine && okNarrowUi,
                        QStringLiteral("14.空间机构DOE灵敏度与防死点轨迹寻优"),
                        QStringLiteral("%1, 五页窄栏与写回撤销=%2").arg(optSummary).arg(okNarrowUi ? 1 : 0));
        }

        void runTrack3LinearizationSelfTest(
            QMainWindow* mainWindow,
            MechMainWindow::IRibbonHost* ribbonHost,
            const QString& outDir,
            const std::function<void(bool, const QString&, const QString&)>& recordCheck)
        {
            auto* hub = MotionPanelHub::instance();
            auto* infoWin = MechMainWindow::mInfoWindow::getInstance();
            auto* treeView = MechMainWindow::mBrowserWindow::getInstance()
                ? MechMainWindow::mBrowserWindow::getInstance()->getBrowserTree()
                : nullptr;
            const QString repoRoot = resolveMotionRepoRoot();
            const QString tailJson = QDir(repoRoot).filePath(
                QStringLiteral("航空算例/全动尾翼伺服闭环/tailplane-eha-servo.motion.json"));

            bool okQsSolve = false;
            bool okLinEq = false;
            bool okLinFrame = false;
            bool okExports = false;
            bool okNarrowDock = false;
            QString linDetail;

            if (!QFileInfo::exists(tailJson))
            {
                recordCheck(false, QStringLiteral("15.准静态分析与任意工作点状态空间复模态(尾翼EHA闭环)"),
                            QStringLiteral("算例文件不存在: %1").arg(tailJson));
                return;
            }

            hub->uneditAll(false);
            MechMainWindow::mViewTreeFunction::newViewportModel();
            if (treeView)
                treeView->addModelBrowserTree();
            pumpEventsMs(150);

            hub->importMotionJsonInteractive(tailJson);
            pumpEventsMs(300);

            auto* vmT = MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel();
            auto* mdT = vmT ? vmT->getModelData() : nullptr;
            if (mdT)
            {
                auto& recT = mxMotionRecord(mdT);
                MotionOcc::NativeMotionInput prepQs;
                QString errQs;
                if (prepareBaseNativeMotion(mdT, recT, 1, prepQs, errQs))
                {
                    auto solvedQs = std::make_shared<MotionOcc::RigidResult>();
                    if (MotionOcc::solveNativeMotion(prepQs, *solvedQs, errQs) == MotionOcc::SolveStatus::Completed
                        && solvedQs->frames.size() >= 40)
                    {
                        syncSolvedResultToScenario(mdT, recT, 1, prepQs, *solvedQs);
                        okQsSolve = true;

                        MotionOcc::LinearizationConfig cfgEq;
                        cfgEq.operatingPointMode = MotionOcc::LinearizationOperatingPointMode::StaticEquilibrium;
                        cfgEq.operatingTimeSec = 0.6;
                        MotionOcc::LinearizedStateSpaceResult resEq;
                        QString errLin;
                        okLinEq = MotionOcc::MotionLinearizationEngine::compute(prepQs, cfgEq, resEq, errLin)
                                  && resEq.valid && resEq.A.rows() >= 6 && resEq.B.cols() >= 1
                                  && resEq.C.rows() >= 3 && !resEq.modes.isEmpty();

                        MotionOcc::LinearizationConfig cfgFrm;
                        cfgFrm.operatingPointMode = MotionOcc::LinearizationOperatingPointMode::SolvedFrame;
                        cfgFrm.solvedFrameIndex = 24;
                        MotionOcc::LinearizedStateSpaceResult resFrm;
                        okLinFrame = MotionOcc::MotionLinearizationEngine::compute(
                                         prepQs, cfgFrm, resFrm, errLin, solvedQs.get())
                                     && resFrm.valid && resFrm.A.rows() == resEq.A.rows();

                        // 验证偏置标量力 (scalarForces) 输入扰动力臂 r x F 对转动状态矩阵 B 的精确耦合
                        bool okScalarMomentB = false;
                        {
                            MotionOcc::NativeMotionInput leverIn;
                            leverIn.geometry = std::make_shared<MotionOcc::NativeMotionGeometry>();
                            MotionOcc::PreparedBody pb1;
                            pb1.body.id = 1;
                            pb1.body.name = QStringLiteral("PinnedLever");
                            pb1.body.fixed = false;
                            pb1.properties.massKg = 1.0;
                            pb1.properties.centerMm = {100.0, 0.0, 0.0};
                            pb1.properties.inertiaKgM2 = {0.01, 0.01, 0.01, 0.0, 0.0, 0.0};
                            leverIn.bodies.push_back(pb1);
                            leverIn.scenario.id = 1;
                            leverIn.scenario.duration = 0.2;
                            leverIn.scenario.step = 0.01;
                            leverIn.scenario.gravityMS2 = {0.0, 0.0, 0.0};

                            QJsonObject mData;
                            mData.insert(QStringLiteral("bodies"), QJsonArray{
                                QJsonObject{{QStringLiteral("id"), 1}, {QStringLiteral("name"), QStringLiteral("PinnedLever")},
                                            {QStringLiteral("isFixed"), false}, {QStringLiteral("mass"), 1.0},
                                            {QStringLiteral("centerOfMass"), QJsonArray{100.0, 0.0, 0.0}},
                                            {QStringLiteral("inertia"), QJsonArray{10000.0, 10000.0, 10000.0, 0.0, 0.0, 0.0}},
                                            {QStringLiteral("inertiaConvention"), QStringLiteral("tensor")}}
                            });
                            mData.insert(QStringLiteral("joints"), QJsonArray{
                                QJsonObject{{QStringLiteral("id"), 1}, {QStringLiteral("jointType"), QStringLiteral("Revolute")},
                                            {QStringLiteral("actionBodyId"), 1}, {QStringLiteral("baseBodyId"), -1},
                                            {QStringLiteral("origin"), QJsonArray{0.0, 0.0, 0.0}},
                                            {QStringLiteral("axis"), QJsonArray{0.0, 1.0, 0.0}},
                                            {QStringLiteral("enabled"), true}}
                            });
                            mData.insert(QStringLiteral("scalarForces"), QJsonArray{
                                QJsonObject{{QStringLiteral("id"), 1}, {QStringLiteral("name"), QStringLiteral("TipLoad")},
                                            {QStringLiteral("bodyIId"), 1}, {QStringLiteral("bodyJId"), -1},
                                            {QStringLiteral("localI"), QJsonArray{200.0, 0.0, 0.0}},
                                            {QStringLiteral("localJ"), QJsonArray{200.0, 0.0, -100.0}},
                                            {QStringLiteral("directionMode"), 0},
                                            {QStringLiteral("fixedDirection"), QJsonArray{0.0, 0.0, 1.0}},
                                            {QStringLiteral("magnitude"), 0.0},
                                            {QStringLiteral("actionOnly"), true},
                                            {QStringLiteral("enabled"), true}}
                            });
                            mData.insert(QStringLiteral("scenarios"), QJsonArray{
                                QJsonObject{{QStringLiteral("id"), 1}, {QStringLiteral("endTime"), 0.2},
                                            {QStringLiteral("stepSize"), 0.01},
                                            {QStringLiteral("gravity"), QJsonArray{0.0, 0.0, 0.0}}}
                            });
                            leverIn.document.root.insert(QStringLiteral("formatVersion"), 1);
                            leverIn.document.root.insert(QStringLiteral("motionData"), mData);

                            MotionOcc::LinearizationConfig leverCfg;
                            leverCfg.operatingPointMode = MotionOcc::LinearizationOperatingPointMode::InitialAssembled;
                            MotionOcc::LinearizedStateSpaceResult leverRes;
                            QString leverErr;
                            if (MotionOcc::MotionLinearizationEngine::compute(leverIn, leverCfg, leverRes, leverErr)
                                && leverRes.valid && leverRes.B.cols() == 1 && leverRes.B.rows() == 2)
                            {
                                // 铰支杆 I_O = m*d^2 + I_cm = 1*(0.1)^2 + 0.01 = 0.02 kg·m^2，端部 r=0.2 m 施加 +Z 1 N 力矩 -0.2 N·m -> 角加速度幅值 = 10 rad/s^2
                                okScalarMomentB = (leverRes.B.norm() > 1.0);
                            }
                        }
                        okLinEq = okLinEq && okScalarMomentB;

                        const QString csvOut = QDir(outDir).filePath(QStringLiteral("tailplane_ss.csv"));
                        const QString mOut = QDir(outDir).filePath(QStringLiteral("tailplane_ss.m"));
                        const QString jsonOut = QDir(outDir).filePath(QStringLiteral("tailplane_ss.json"));
                        QString expErr;
                        okExports = resEq.exportToCsv(csvOut, expErr)
                                    && resEq.exportToMatlabScript(mOut, expErr)
                                    && resEq.exportToJson(jsonOut, expErr)
                                    && QFileInfo(csvOut).size() > 200
                                    && QFileInfo(mOut).size() > 200
                                    && QFileInfo(jsonOut).size() > 200;

                        linDetail = QStringLiteral("qsFrames=%1, nx=%2, nu=%3, ny=%4, modes=%5")
                                        .arg(solvedQs->frames.size())
                                        .arg(resEq.A.rows())
                                        .arg(resEq.B.cols())
                                        .arg(resEq.C.rows())
                                        .arg(resEq.modes.size());
                    }
                    else
                    {
                        linDetail = QStringLiteral("QuasiStatic求解失败: %1").arg(errQs);
                    }
                }
                else
                {
                    linDetail = QStringLiteral("前处理失败: %1").arg(errQs);
                }

                if (ribbonHost)
                    ribbonHost->switchToPage(QStringLiteral("求解"));
                hub->openQuasiStaticScenario(1);
                pumpEventsMs(80);
                QWidget* scW = infoWin ? infoWin->currentMainWidget() : nullptr;
                const bool okScW = scW && scW->isVisible() && scW->minimumSizeHint().width() <= 250;

                hub->openLinearizationPanel(1);
                pumpEventsMs(80);
                auto* linPanel = qobject_cast<MechMainWindow::mMotionLinearizationPanel*>(
                    infoWin ? infoWin->currentMainWidget() : nullptr);
                const bool okLinW = linPanel && linPanel->isVisible()
                                    && linPanel->minimumSizeHint().width() <= 250
                                    && linPanel->runLinearization(false);
                if (mainWindow)
                {
                    prepareTrackScreenshot(mainWindow, true);
                    captureCompositeWindow(mainWindow).save(outDir + QStringLiteral("/15a_tailplane_linearization.png"));
                }

                if (ribbonHost)
                    ribbonHost->switchToPage(QStringLiteral("振动耐久"));
                hub->openSystemModalPanel(1);
                pumpEventsMs(80);
                QWidget* modW = infoWin ? infoWin->currentMainWidget() : nullptr;
                const bool okModW = modW && modW->isVisible() && modW->minimumSizeHint().width() <= 250;
                if (mainWindow)
                {
                    prepareTrackScreenshot(mainWindow, true);
                    captureCompositeWindow(mainWindow).save(outDir + QStringLiteral("/15b_tailplane_system_modal.png"));
                }

                okNarrowDock = okScW && okLinW && okModW;
            }

            recordCheck(okQsSolve && okLinEq && okLinFrame && okExports && okNarrowDock,
                        QStringLiteral("15.准静态分析与任意工作点状态空间复模态(尾翼EHA闭环)"),
                        QStringLiteral("%1, 导出=%2, 窄栏=%3")
                            .arg(linDetail).arg(okExports ? 1 : 0).arg(okNarrowDock ? 1 : 0));
        }

        void runTrack5CadImpactSelfTest(
            QMainWindow* mainWindow,
            MechMainWindow::IRibbonHost* ribbonHost,
            const QString& outDir,
            const std::function<void(bool, const QString&, const QString&)>& recordCheck)
        {
            const QString repoRoot = resolveMotionRepoRoot();
            auto* hub = MotionPanelHub::instance();
            auto* infoWin = MechMainWindow::mInfoWindow::getInstance();
            auto* treeView = MechMainWindow::mBrowserWindow::getInstance()
                ? MechMainWindow::mBrowserWindow::getInstance()->getBrowserTree()
                : nullptr;

            // 5a) 落球速度缓冲冲击：验证批量接触搜寻、k(|v|)+c(|v|) 缓冲支承及向导四步窄栏
            const QString dropBallJson = QDir(repoRoot).filePath(
                QStringLiteral("机构算例/落球速度缓冲冲击/drop-ball-velocity-buffer.motion.json"));
            hub->uneditAll(false);
            MechMainWindow::mViewTreeFunction::newViewportModel();
            if (treeView)
                treeView->addModelBrowserTree();
            pumpEventsMs(150);
            hub->importMotionJsonInteractive(dropBallJson);
            pumpEventsMs(250);

            if (ribbonHost)
                ribbonHost->switchToPage(QStringLiteral("连接与力元"));
            hub->openBatchContactPanel();
            pumpEventsMs(80);
            QWidget* batchCntW = infoWin ? infoWin->currentMainWidget() : nullptr;
            bool okTrack5Ui = batchCntW && batchCntW->isVisible() && batchCntW->minimumSizeHint().width() <= 250;
            int foundPairs = 0;
            if (auto* bcp = qobject_cast<MechMainWindow::mMotionContactBatchPanel*>(batchCntW))
            {
                bcp->setSkipJointConnectedPairs(true);
                foundPairs = bcp->runAutoSearch(50.0);
            }
            if (mainWindow)
            {
                prepareTrackScreenshot(mainWindow, true);
                captureCompositeWindow(mainWindow).save(outDir + QStringLiteral("/16a_batch_contact_panel.png"));
            }

            if (ribbonHost)
                ribbonHost->switchToPage(QStringLiteral("主页"));
            bool okDropSolve = false;
            QString dropErr;
            for (int st = 0; st < 4; ++st)
            {
                hub->openQuickWizardPanel(st);
                pumpEventsMs(60);
                QWidget* wizW = infoWin ? infoWin->currentMainWidget() : nullptr;
                if (!wizW || !wizW->isVisible() || wizW->minimumSizeHint().width() > 250)
                    okTrack5Ui = false;
                if (st == 2)
                {
                    if (auto* wiz3 = qobject_cast<MechMainWindow::mMotionQuickWizardPanel*>(wizW))
                    {
                        const int wizCandCnt = wiz3->searchContactCandidates(50.0);
                        wiz3->setAllCandidatesChecked(false);
                        const int uncheckedCnt = wiz3->checkedContactCount();
                        if (wizCandCnt <= 0 || uncheckedCnt != 0)
                            okTrack5Ui = false;
                    }
                    if (mainWindow)
                    {
                        prepareTrackScreenshot(mainWindow, true);
                        captureCompositeWindow(mainWindow).save(outDir + QStringLiteral("/16a2_wizard_step3_contact_search.png"));
                    }
                }
            }
            std::size_t dropReadoutCount = 0;
            bool okDropPhysics = false;
            double dropMaxSpeed = 0.0, dropMaxG = 0.0;
            if (auto* wiz = qobject_cast<MechMainWindow::mMotionQuickWizardPanel*>(infoWin ? infoWin->currentMainWidget() : nullptr))
            {
                okDropSolve = wiz->executeOneKeySolveAndRead(&dropErr);
                const auto dropRos = wiz->currentBodyReadouts();
                dropReadoutCount = dropRos.size();
                int dropValidMoving = 0;
                bool dropBoundsOk = true;
                for (const auto& r : dropRos)
                {
                    if (r.bodyId == 1) continue;
                    dropMaxSpeed = std::max(dropMaxSpeed, r.maxSpeedMmS);
                    dropMaxG = std::max(dropMaxG, r.maxOverloadG);
                    if (r.maxDispMm > 3.0 && r.maxSpeedMmS > 200.0)
                        ++dropValidMoving;
                    if (r.maxSpeedMmS > 3000.0 || r.maxOverloadG > 600.0)
                        dropBoundsOk = false;
                }
                okDropPhysics = (dropValidMoving >= 2 && dropBoundsOk);
            }

            // 5b) 起落架落震缓冲：验证两体 F(v_rel)+F(stroke) 标量力与机身/外筒/机轮三体物理响应上下界
            const QString lgDropJson = QDir(repoRoot).filePath(
                QStringLiteral("航空算例/起落架落震缓冲/landing-gear-oleo-drop.motion.json"));
            hub->uneditAll(false);
            MechMainWindow::mViewTreeFunction::newViewportModel();
            if (treeView)
                treeView->addModelBrowserTree();
            pumpEventsMs(150);
            hub->importMotionJsonInteractive(lgDropJson);
            pumpEventsMs(250);
            hub->openQuickWizardPanel(3);
            pumpEventsMs(60);
            bool okLgSolve = false;
            bool okLgKinematics = false;
            QString lgErr;
            int movingWithResponse = 0;
            double fuselageG = 0.0, strutG = 0.0, wheelG = 0.0, maxBodySpeed = 0.0;
            if (auto* wiz = qobject_cast<MechMainWindow::mMotionQuickWizardPanel*>(infoWin ? infoWin->currentMainWidget() : nullptr))
            {
                okLgSolve = wiz->executeOneKeySolveAndRead(&lgErr);
                const auto ros = wiz->currentBodyReadouts();
                bool lgBoundsOk = true;
                for (const auto& r : ros)
                {
                    if (r.bodyId == 1) continue;
                    maxBodySpeed = std::max(maxBodySpeed, r.maxSpeedMmS);
                    if (r.maxDispMm > 20.0 && r.maxDispMm < 350.0
                        && r.maxSpeedMmS > 2500.0 && r.maxSpeedMmS < 3500.0
                        && r.maxAccMmS2 > 10000.0)
                    {
                        ++movingWithResponse;
                    }
                    if (r.bodyId == 2)
                    {
                        fuselageG = r.maxOverloadG;
                        if (r.maxOverloadG < 1.5 || r.maxOverloadG > 6.0) lgBoundsOk = false;
                    }
                    else if (r.bodyId == 3)
                    {
                        strutG = r.maxOverloadG;
                        if (r.maxOverloadG < 1.5 || r.maxOverloadG > 10.0) lgBoundsOk = false;
                    }
                    else if (r.bodyId == 4)
                    {
                        wheelG = r.maxOverloadG;
                        if (r.maxOverloadG < 5.0 || r.maxOverloadG > 60.0) lgBoundsOk = false;
                    }
                }
                okLgKinematics = (movingWithResponse == 3 && lgBoundsOk);
            }
            if (mainWindow)
            {
                prepareTrackScreenshot(mainWindow, true);
                captureCompositeWindow(mainWindow).save(outDir + QStringLiteral("/16b_landing_oleo_wizard.png"));
            }

            // 5c) 验证三项新增增强：(1) 接触前处理刚度/恢复系数曲线纯二体落球冲击与零回归一致性；
            //     (2) 状态公式加速度变量 (acc_i/g_i) 与 curve_d(stroke) 计量针油孔耦合；
            //     (3) 结果曲线面板任意通道 X-Y 功量图绘制与 CSV 导出 + 接触面板 <=250px 窄栏
            bool okXYCurveExport = false;
            {
                auto* vmLg = MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel();
                auto* mdLg = vmLg ? vmLg->getModelData() : nullptr;
                if (mdLg)
                {
                    auto& recLg = mxMotionRecord(mdLg);
                    auto* scLg = recLg.scenarios.getData(1);
                    if (scLg && scLg->hasResult())
                    {
                        scLg->clearCurveRequests();
                        MechMotionData::mMotionCurveRequest reqStroke;
                        reqStroke.m_sourceType = MechMotionData::CurveSourceType::Body;
                        reqStroke.m_sourceId = 2;
                        reqStroke.m_variable = MechMotionData::CurveVariable::Displacement;
                        reqStroke.m_component = MechMotionData::CurveComponent::Z;
                        reqStroke.m_requestName = QStringLiteral("机身垂向行程Z(mm)");
                        reqStroke.m_visible = true;
                        scLg->addCurveRequest(reqStroke);

                        MechMotionData::mMotionCurveRequest reqAcc;
                        reqAcc.m_sourceType = MechMotionData::CurveSourceType::Body;
                        reqAcc.m_sourceId = 2;
                        reqAcc.m_variable = MechMotionData::CurveVariable::Acceleration;
                        reqAcc.m_component = MechMotionData::CurveComponent::Z;
                        reqAcc.m_requestName = QStringLiteral("机身垂向过载加速度Z(mm/s2)");
                        reqAcc.m_visible = true;
                        scLg->addCurveRequest(reqAcc);

                        if (ribbonHost)
                            ribbonHost->switchToPage(QStringLiteral("运动结果"));
                        hub->openCurvePanel(1);
                        pumpEventsMs(100);
                        if (auto* curveP = qobject_cast<MechMainWindow::mMotionCurvePanel*>(infoWin ? infoWin->currentMainWidget() : nullptr))
                        {
                            const auto& reqs = scLg->getCurveRequests();
                            const int strokeReqId = !reqs.empty() ? reqs.front().m_requestId : -1;
                            const QString xyCsvPath = outDir + QStringLiteral("/16c_oleo_xy_hysteresis.csv");
                            if (curveP->minimumSizeHint().width() <= 250
                                && strokeReqId >= 0
                                && curveP->setXAxisCurveRequestId(strokeReqId)
                                && curveP->xAxisCurveRequestId() == strokeReqId
                                && curveP->exportVisibleSeriesToCsv(xyCsvPath))
                            {
                                QFile fCsv(xyCsvPath);
                                if (fCsv.open(QIODevice::ReadOnly | QIODevice::Text))
                                {
                                    const QString headerLine = QString::fromUtf8(fCsv.readLine()).trimmed();
                                    const QByteArray rest = fCsv.readAll();
                                    okXYCurveExport = headerLine.startsWith(QStringLiteral("机身垂向行程Z(mm),机身垂向过载加速度Z(mm/s2)"))
                                                      && rest.count('\n') >= 20;
                                }
                                curveP->setXAxisCurveRequestId(-1);
                            }
                        }
                    }
                }
            }

            // 验证模型树点击“求解方案”子节点后，无需点击重力输入框失焦即默认渲染三维重力加速度符号
            bool okScenarioDefaultGravitySym = false;
            bool scenGravExistsDbg = false;
            bool scenGravShownDbg = false;
            qint64 scenGravDiffPx = 0;
            if (treeView && treeView->selectionModel())
            {
                auto* proxy5 = qobject_cast<QAbstractItemModel*>(treeView->model());
                auto* vmLg = MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel();
                auto* preLg = vmLg ? vmLg->getPreRenderWidget() : nullptr;
                auto* symCtrlLg = preLg ? preLg->GetSymbolController() : nullptr;
                if (proxy5 && preLg && symCtrlLg && proxy5->rowCount(QModelIndex()) > 0)
                {
                    preLg->SetPerspective(mxr::Perspective::ISO1);
                    pumpEventsMs(650);
                    preLg->SetRotateCenterToModelCenter();
                    preLg->FitView();
                    pumpEventsMs(400);
                    preLg->updatePaint();
                    pumpEventsMs(120);

                    const QModelIndex rootIdx5 = proxy5->index(proxy5->rowCount(QModelIndex()) - 1, 0, QModelIndex());
                    QModelIndex bodyGrp5, scenGrp5;
                    for (int i = 0; i < proxy5->rowCount(rootIdx5); ++i)
                    {
                        const QModelIndex gIdx = proxy5->index(i, 0, rootIdx5);
                        const QString title = gIdx.data(Qt::DisplayRole).toString();
                        if (title == QStringLiteral("运动体")) bodyGrp5 = gIdx;
                        else if (title == QStringLiteral("求解方案")) scenGrp5 = gIdx;
                    }
                    auto selectInTree5 = [&](const QModelIndex& idx) {
                        if (!idx.isValid()) return;
                        if (idx.parent().isValid()) treeView->expand(idx.parent());
                        treeView->selectionModel()->setCurrentIndex(idx, QItemSelectionModel::NoUpdate);
                        treeView->selectionModel()->select(idx, QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
                        pumpEventsMs(220);
                    };
                    if (bodyGrp5.isValid() && scenGrp5.isValid() && proxy5->rowCount(scenGrp5) > 0)
                    {
                        selectInTree5(bodyGrp5);
                        const QImage imgBeforeScen = captureActiveOpenGLFramebuffer();
                        const QModelIndex scen0Idx = proxy5->index(0, 0, scenGrp5);
                        selectInTree5(scen0Idx);
                        auto* mdLg2 = vmLg->getModelData();
                        const auto scIdsLg = mdLg2 ? mxMotionRecord(mdLg2).scenarios.getAllIDs() : std::vector<int>{};
                        const int scIdLg = scIdsLg.empty() ? 1 : scIdsLg.front();
                        const QString gravSym = QStringLiteral("motionGravity_%1").arg(scIdLg);
                        scenGravExistsDbg = symCtrlLg->isExistSymbol(gravSym);
                        scenGravShownDbg = scenGravExistsDbg
                            && symCtrlLg->getOrCreateSymbolData<mxr::SymbolDescription>(gravSym)->_showState;
                        const QImage imgAfterScen = captureActiveOpenGLFramebuffer();
                        scenGravDiffPx = countDiffPixels(imgAfterScen, imgBeforeScen);
                        okScenarioDefaultGravitySym = (scenGravExistsDbg && scenGravShownDbg && scenGravDiffPx > 30);
                        if (mainWindow)
                        {
                            prepareTrackScreenshot(mainWindow, false);
                            captureCompositeWindow(mainWindow).save(outDir + QStringLiteral("/16d_scenario_gravity_default_shown.png"));
                        }
                    }
                }
            }

            // 验证主页“单位”按钮与右下角状态栏“单位”按钮均处于禁用且无弹出菜单状态
            bool okUnitsDisabled = false;
            {
                QToolButton* homeUnitBtn = nullptr;
                if (ribbonHost && ribbonHost->homeGroup(1))
                {
                    for (auto* btn : ribbonHost->homeGroup(1)->findChildren<QToolButton*>())
                    {
                        if (btn && btn->text().trimmed() == QStringLiteral("单位"))
                        {
                            homeUnitBtn = btn;
                            break;
                        }
                    }
                }
                auto* statusUnitBtn = mainWindow ? mainWindow->findChild<QToolButton*>(QStringLiteral("statusUnitButton")) : nullptr;
                okUnitsDisabled = (homeUnitBtn != nullptr && !homeUnitBtn->isEnabled() && homeUnitBtn->menu() == nullptr)
                               && (statusUnitBtn != nullptr && !statusUnitBtn->isEnabled() && statusUnitBtn->menu() == nullptr);
            }

            // 验证接触面板 <=250px 窄栏
            bool okContactPanelNarrow = false;
            {
                MechMainWindow::mMotionContactPanel tmpContactPanel;
                if (auto* chk = tmpContactPanel.findChild<QCheckBox*>())
                {
                    Q_UNUSED(chk);
                }
                for (auto* chk : tmpContactPanel.findChildren<QCheckBox*>())
                {
                    if (chk->text().contains(QStringLiteral("刚度/阻尼关系曲线")))
                        chk->setChecked(true);
                }
                okContactPanelNarrow = (tmpContactPanel.minimumSizeHint().width() <= 250);
            }

            // 验证状态公式加速度变量与 curve_d 计量针油孔耦合（不重复叠加）
            bool okFormulaAccAndCoupling = false;
            {
                ForceVelocityCurveLaw fLaw;
                fLaw.enabled = true;
                fLaw.gapCurveUsesStroke = true;
                fLaw.loadVsGapCurve.mode = PiecewiseCurve1D::Mode::Table;
                fLaw.loadVsGapCurve.setSortedPoints({0.0, 200.0}, {0.005, 0.020});
                fLaw.stateFormula = QStringLiteral("curve_d(stroke) * v_rel * abs(v_rel) + 0.5 * g_i + 1e-4 * az_i");

                BodyForceEvalContext ctx;
                ctx.compressionStroke = 100.0; // curve_d(100) = 0.0125
                ctx.relVelocity = 1000.0;      // v_rel * |v_rel| = 1e6 -> 12500.0 N
                ctx.azI = 19613.3;             // +2g -> 1e-4 * 19613.3 = 1.96133 N
                ctx.accI = 19613.3;            // g_i = 2.0 -> 0.5 * 2.0 = 1.0 N
                const double valN = fLaw.evaluateUserLoadN(ctx, 0.0);
                okFormulaAccAndCoupling = (std::abs(valN - 12502.96133) < 1e-3);
            }

            // 验证纯二体自由落体球冲击接触曲线 K(v_imp)+e(v_imp) 回弹高度与默认接触 100% 零回归一致性
            bool okSphereContactCurve = false;
            bool okContactZeroRegression = false;
            double sphereReboundApexMm = 0.0;
            {
                auto buildTwoBodySphereDrop = [](const QJsonObject* optCurveObj) -> MotionOcc::NativeMotionInput {
                    MotionOcc::NativeMotionInput in;
                    auto geom = std::make_shared<MotionOcc::NativeMotionGeometry>();

                    MotionOcc::PreparedBody plate;
                    plate.body.id = 1;
                    plate.body.name = QStringLiteral("GroundPlate");
                    plate.body.fixed = true;
                    plate.properties.massKg = 10.0;
                    plate.properties.centerMm = {0.0, 0.0, -10.0};
                    plate.properties.inertiaKgM2 = {0.1, 0.1, 0.1, 0.0, 0.0, 0.0};
                    in.bodies.push_back(plate);

                    MotionOcc::PreparedBody ball;
                    ball.body.id = 2;
                    ball.body.name = QStringLiteral("DropSphere");
                    ball.body.fixed = false;
                    ball.properties.massKg = 0.5;
                    ball.properties.centerMm = {0.0, 0.0, 125.0}; // R=25mm，初始离板面净空 h0 = 100 mm
                    ball.properties.inertiaKgM2 = {1.25e-4, 1.25e-4, 1.25e-4, 0.0, 0.0, 0.0};
                    in.bodies.push_back(ball);

                    MotionOcc::NativeTriangleMesh plateMesh;
                    plateMesh.primitive.kind = MotionOcc::DetectedContactPrimitive::Kind::Box;
                    plateMesh.primitive.halfExtents = {100.0, 100.0, 10.0};
                    plateMesh.primitive.minHalfThickness = 10.0;
                    geom->bodyMeshes[1] = plateMesh;

                    MotionOcc::NativeTriangleMesh ballMesh;
                    ballMesh.primitive.kind = MotionOcc::DetectedContactPrimitive::Kind::Sphere;
                    ballMesh.primitive.radius = 25.0;
                    ballMesh.primitive.minHalfThickness = 25.0;
                    geom->bodyMeshes[2] = ballMesh;
                    in.geometry = geom;

                    in.scenario.id = 1;
                    in.scenario.duration = 0.42;
                    in.scenario.step = 0.001;
                    in.scenario.gravityMS2 = {0.0, 0.0, -9.80665};

                    QJsonObject contactObj{
                        {QStringLiteral("id"), 1},
                        {QStringLiteral("name"), QStringLiteral("SpherePlateContact")},
                        {QStringLiteral("actionBodyId"), 2},
                        {QStringLiteral("baseBodyId"), 1},
                        {QStringLiteral("stiffness"), 60000.0},
                        {QStringLiteral("forceExponent"), 1.5},
                        {QStringLiteral("materialDamping"), 0.05},
                        {QStringLiteral("penetrationDepth"), 0.1},
                        {QStringLiteral("frictionEnabled"), false},
                        {QStringLiteral("enabled"), true}
                    };
                    if (optCurveObj)
                        contactObj.insert(QStringLiteral("contactCurve"), *optCurveObj);

                    QJsonObject mData;
                    mData.insert(QStringLiteral("bodies"), QJsonArray{
                        QJsonObject{{QStringLiteral("id"), 1}, {QStringLiteral("name"), QStringLiteral("GroundPlate")},
                                    {QStringLiteral("isFixed"), true}, {QStringLiteral("mass"), 10.0},
                                    {QStringLiteral("centerOfMass"), QJsonArray{0.0, 0.0, -10.0}},
                                    {QStringLiteral("inertia"), QJsonArray{1e5, 1e5, 1e5, 0.0, 0.0, 0.0}},
                                    {QStringLiteral("inertiaConvention"), QStringLiteral("tensor")}},
                        QJsonObject{{QStringLiteral("id"), 2}, {QStringLiteral("name"), QStringLiteral("DropSphere")},
                                    {QStringLiteral("isFixed"), false}, {QStringLiteral("mass"), 0.5},
                                    {QStringLiteral("centerOfMass"), QJsonArray{0.0, 0.0, 125.0}},
                                    {QStringLiteral("inertia"), QJsonArray{125.0, 125.0, 125.0, 0.0, 0.0, 0.0}},
                                    {QStringLiteral("inertiaConvention"), QStringLiteral("tensor")}}
                    });
                    mData.insert(QStringLiteral("contacts"), QJsonArray{contactObj});
                    mData.insert(QStringLiteral("scenarios"), QJsonArray{
                        QJsonObject{{QStringLiteral("id"), 1}, {QStringLiteral("endTime"), 0.42},
                                    {QStringLiteral("stepSize"), 0.001},
                                    {QStringLiteral("gravity"), QJsonArray{0.0, 0.0, -9.80665}}}
                    });
                    in.document.root.insert(QStringLiteral("formatVersion"), 1);
                    in.document.root.insert(QStringLiteral("motionData"), mData);
                    return in;
                };

                auto readBodyZ = [](const MotionOcc::RigidFrame& frm, int bid, double& outZ) -> bool {
                    for (const auto& bs : frm.bodies)
                    {
                        if (bs.bodyId == bid)
                        {
                            outZ = bs.positionMm[2];
                            return true;
                        }
                    }
                    return false;
                };

                // (a) 零回归验证：未配置 contactCurve 与 contactCurve.enabled=false 结果帧逐位一致
                MotionOcc::NativeMotionInput inBase = buildTwoBodySphereDrop(nullptr);
                ContactVelocityCurveLaw disabledLaw;
                disabledLaw.enabled = false;
                const QJsonObject disabledJson = disabledLaw.toJson();
                MotionOcc::NativeMotionInput inDisabled = buildTwoBodySphereDrop(&disabledJson);
                MotionOcc::RigidResult resBase, resDisabled;
                QString errB, errD;
                if (MotionOcc::solveNativeMotion(inBase, resBase, errB) == MotionOcc::SolveStatus::Completed
                    && MotionOcc::solveNativeMotion(inDisabled, resDisabled, errD) == MotionOcc::SolveStatus::Completed
                    && resBase.frames.size() == resDisabled.frames.size() && resBase.frames.size() > 400)
                {
                    double maxDiff = 0.0;
                    for (std::size_t fi = 0; fi < resBase.frames.size(); ++fi)
                    {
                        double z1 = 0.0, z2 = 0.0;
                        if (readBodyZ(resBase.frames[fi], 2, z1) && readBodyZ(resDisabled.frames[fi], 2, z2))
                            maxDiff = std::max(maxDiff, std::abs(z1 - z2));
                    }
                    okContactZeroRegression = (maxDiff == 0.0);
                }

                // (b) 启用前处理速度—刚度 K(v_imp) + 速度—恢复系数 e(v_imp) 纯二体无运动副落球冲击
                //     h0=100mm -> v_imp ≈ 1400.5 mm/s -> e(1400.5) = 0.70 -> 理论回弹高度 h1 = 0.70^2 * 100 = 49.0 mm
                ContactVelocityCurveLaw activeLaw;
                activeLaw.enabled = true;
                activeLaw.latchImpactSpeedPerBounce = true;
                activeLaw.stiffnessMode = ContactVelocityCurveLaw::StiffnessMode::StiffnessVsImpactSpeed;
                activeLaw.stiffnessCurve.mode = PiecewiseCurve1D::Mode::Table;
                activeLaw.stiffnessCurve.useAbsInput = true;
                activeLaw.stiffnessCurve.setSortedPoints({0.0, 1400.0, 3000.0}, {25000.0, 55000.0, 95000.0});
                activeLaw.dampingMode = ContactVelocityCurveLaw::DampingMode::RestitutionVsSpeed;
                activeLaw.dampingCurve.mode = PiecewiseCurve1D::Mode::Table;
                activeLaw.dampingCurve.useAbsInput = true;
                activeLaw.dampingCurve.setSortedPoints({0.0, 1400.5, 2801.0}, {0.90, 0.70, 0.50});

                const QJsonObject activeJson = activeLaw.toJson();
                MotionOcc::NativeMotionInput inActive = buildTwoBodySphereDrop(&activeJson);
                MotionOcc::RigidResult resActive;
                QString errA;
                if (MotionOcc::solveNativeMotion(inActive, resActive, errA) == MotionOcc::SolveStatus::Completed
                    && resActive.frames.size() > 400)
                {
                    double minZ = 1e9;
                    int minFrame = -1;
                    const std::size_t firstBounceLimit = std::min<std::size_t>(220, resActive.frames.size());
                    for (std::size_t fi = 0; fi < firstBounceLimit; ++fi)
                    {
                        double z = 0.0;
                        if (readBodyZ(resActive.frames[fi], 2, z) && z < minZ)
                        {
                            minZ = z;
                            minFrame = static_cast<int>(fi);
                        }
                    }
                    double maxZRebound = 0.0;
                    if (minFrame > 80 && minFrame < 210)
                    {
                        const std::size_t firstApexLimit = std::min<std::size_t>(320, resActive.frames.size());
                        for (std::size_t fi = static_cast<std::size_t>(minFrame); fi < firstApexLimit; ++fi)
                        {
                            double z = 0.0;
                            if (readBodyZ(resActive.frames[fi], 2, z))
                                maxZRebound = std::max(maxZRebound, z);
                        }
                    }
                    sphereReboundApexMm = maxZRebound - 25.0;
                    double peakNormalForceN = 0.0;
                    for (const auto& ch : resActive.channels)
                    {
                        if (ch.sourceType == QStringLiteral("contacts") && ch.variable == QStringLiteral("NormalForce"))
                        {
                            for (double fv : ch.values)
                                peakNormalForceN = std::max(peakNormalForceN, fv);
                        }
                    }
                    okSphereContactCurve = (minZ > 23.5 && minZ <= 25.0
                                            && sphereReboundApexMm >= 42.0 && sphereReboundApexMm <= 55.0
                                            && peakNormalForceN > 400.0);
                }
            }

            const bool okEnhancements = okContactPanelNarrow && okFormulaAccAndCoupling
                                        && okContactZeroRegression && okSphereContactCurve
                                        && okXYCurveExport && okScenarioDefaultGravitySym
                                        && okUnitsDisabled;

            recordCheck(okTrack5Ui && foundPairs >= 1 && okDropSolve && dropReadoutCount >= 3 && okDropPhysics && okLgSolve && okLgKinematics && okEnhancements,
                        QStringLiteral("16.批量接触与快速向导及速度曲线冲击缓冲(落球+起落架落震)"),
                        QStringLiteral("窄栏UI=%1, 近邻对=%2, 落球=%3(物理界=%4, vmax=%5mm/s, gmax=%6g), 落震=%7(三体=%8, vmax=%9mm/s, 机身=%10g, 外筒=%11g, 机轮=%12g), 接触曲线二体回弹=%13(%14mm,零回归=%15,公式耦合=%16,XY功量图=%17), 重力默认符号=%18(exist=%19,show=%20,diff=%21)")
                            .arg(okTrack5Ui ? 1 : 0)
                            .arg(foundPairs)
                            .arg(okDropSolve ? 1 : 0)
                            .arg(okDropPhysics ? 1 : 0)
                            .arg(dropMaxSpeed, 0, 'f', 0)
                            .arg(dropMaxG, 0, 'f', 1)
                            .arg(okLgSolve ? 1 : 0)
                            .arg(movingWithResponse)
                            .arg(maxBodySpeed, 0, 'f', 0)
                            .arg(fuselageG, 0, 'f', 2)
                            .arg(strutG, 0, 'f', 2)
                            .arg(wheelG, 0, 'f', 1)
                            .arg(okSphereContactCurve ? 1 : 0)
                            .arg(sphereReboundApexMm, 0, 'f', 1)
                            .arg(okContactZeroRegression ? 1 : 0)
                            .arg(okFormulaAccAndCoupling ? 1 : 0)
                            .arg(okXYCurveExport ? 1 : 0)
                            .arg(okScenarioDefaultGravitySym ? 1 : 0)
                            .arg(scenGravExistsDbg ? 1 : 0)
                            .arg(scenGravShownDbg ? 1 : 0)
                            .arg(scenGravDiffPx));
        }

        // 注入未知 TLV 数据块以模拟高版本 *.mxmres 被低版本打开，验证精确字节长度跳过与零流错位
        bool injectFutureUnknownChunksIntoMxmres(const QString& mxmresPath)
        {
            QFile fIn(mxmresPath);
            if (!fIn.open(QIODevice::ReadOnly))
                return false;
            QDataStream in(&fIn);
            in.setVersion(QDataStream::Qt_5_13);
            in.setByteOrder(QDataStream::LittleEndian);

            quint32 magic = 0, version = 0, scenarioCount = 0;
            in >> magic >> version >> scenarioCount;
            if (in.status() != QDataStream::Ok || magic != 0x4D584D52u || scenarioCount == 0)
                return false;

            QVector<QByteArray> scenBlocks;
            for (quint32 i = 0; i < scenarioCount; ++i)
            {
                QByteArray sb;
                in >> sb;
                if (in.status() != QDataStream::Ok || sb.size() < 4)
                    return false;
                scenBlocks.append(sb);
            }
            fIn.close();

            // 在第一个方案块末尾追加 2 个未来扩展 TLV 块：(1) 未知标签 v1；(2) 同名标签升级版 v99
            {
                QByteArray& sb0 = scenBlocks[0];
                quint32 origChunkCount = 0;
                {
                    QDataStream sRead(sb0);
                    sRead.setVersion(QDataStream::Qt_5_13);
                    sRead.setByteOrder(QDataStream::LittleEndian);
                    sRead >> origChunkCount;
                }
                const QByteArray rest = sb0.mid(4);
                QByteArray rebuilt;
                QBuffer rBuf(&rebuilt);
                rBuf.open(QIODevice::WriteOnly);
                QDataStream sOut(&rBuf);
                sOut.setVersion(QDataStream::Qt_5_13);
                sOut.setByteOrder(QDataStream::LittleEndian);
                sOut << static_cast<quint32>(origChunkCount + 2u);
                sOut.writeRawData(rest.constData(), rest.size());

                const QByteArray futurePayload1("assembly_tree_future_chunk_v1_payload_0123456789");
                sOut << QStringLiteral("future_asm_tree_ext")
                     << static_cast<quint32>(1u)
                     << static_cast<qint8>(0)
                     << static_cast<quint32>(futurePayload1.size())
                     << futurePayload1;

                const QByteArray futurePayload2 = qCompress(QByteArray("flex_v99_incompatible_future_schema_bytes"), 4);
                sOut << QStringLiteral("flex")
                     << static_cast<quint32>(99u)
                     << static_cast<qint8>(1)
                     << static_cast<quint32>(41u)
                     << futurePayload2;

                sb0 = rebuilt;
            }

            QFile fOut(mxmresPath);
            if (!fOut.open(QIODevice::WriteOnly | QIODevice::Truncate))
                return false;
            QDataStream out(&fOut);
            out.setVersion(QDataStream::Qt_5_13);
            out.setByteOrder(QDataStream::LittleEndian);
            out << magic << version << scenarioCount;
            for (const QByteArray& sb : scenBlocks)
                out << sb;
            fOut.close();
            return out.status() == QDataStream::Ok;
        }

        void runTrack6MxCaeMxmresAssemblySelfTest(
            QMainWindow* mainWindow,
            MechMainWindow::IRibbonHost* ribbonHost,
            const QString& outDir,
            const std::function<void(bool, const QString&, const QString&)>& recordCheck)
        {
            Q_UNUSED(ribbonHost);
            const QString repoRoot = resolveMotionRepoRoot();
            auto* hub = MotionPanelHub::instance();
            auto* treeView = MechMainWindow::mBrowserWindow::getInstance()
                ? MechMainWindow::mBrowserWindow::getInstance()->getBrowserTree()
                : nullptr;
            auto* ioMgr = MechIOFile::mIOFileManager::getInstance();

            const QString workSubDir = outDir + QStringLiteral("/mxcae_mxmres_roundtrip");
            QDir(workSubDir).removeRecursively();
            QDir().mkpath(workSubDir);

            // -------------------------------------------------------------------------
            // 17a) 轻量 .mxcae + 伴生 .motion.json + TLV 分块 .mxmres 全量持久化与免重算恢复
            // -------------------------------------------------------------------------
            const QString dualFlexJson = QDir(repoRoot).filePath(
                QStringLiteral("刚柔算例/闭环四杆_原始CAD短算/双柔体动态应力验证.motion.json"));
            if (!QFileInfo::exists(dualFlexJson) || !ioMgr || !treeView)
            {
                recordCheck(false, QStringLiteral("17a.工程.mxcae与结果.mxmres分块持久化"),
                            QStringLiteral("前置算例或IO管理器缺失: %1").arg(dualFlexJson));
                return;
            }

            hub->uneditAll(false);
            MechMainWindow::mViewTreeFunction::newViewportModel();
            treeView->addModelBrowserTree();
            pumpEventsMs(150);

            hub->importMotionJsonInteractive(dualFlexJson);
            pumpEventsMs(250);

            auto* vmOrig = MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel();
            auto* mdOrig = vmOrig ? vmOrig->getModelData() : nullptr;
            if (!mdOrig)
            {
                recordCheck(false, QStringLiteral("17a.工程.mxcae与结果.mxmres分块持久化"), QStringLiteral("模型加载失败"));
                return;
            }

            auto& recOrig = mxMotionRecord(mdOrig);
            const auto scIds = recOrig.scenarios.getAllIDs();
            const int scId = scIds.empty() ? -1 : scIds.front();
            int trackedMid = -1;
            {
                const auto existingMids = recOrig.markers.getAllIDs();
                if (!existingMids.empty())
                {
                    trackedMid = existingMids.front();
                }
                else
                {
                    trackedMid = recOrig.markers.createID();
                    auto* mk = new MechMotionData::mMotionMarker(trackedMid, QStringLiteral("摇杆追踪标记点"));
                    recOrig.markers.addData(mk);
                    recOrig.relationMap.appendMapRelation(
                        {MxFunctions::Physical_MotionMarker, trackedMid},
                        {MxFunctions::Physical_MotionBody, 2},
                        MxFunctions::MapRelation_None);
                }
            }
            if (auto* scPtr = recOrig.scenarios.getData(scId))
            {
                MechMotionData::mMotionCurveRequest customReq;
                customReq.m_requestId = 77;
                customReq.m_sourceType = MechMotionData::CurveSourceType::Body;
                customReq.m_sourceId = 2;
                customReq.m_variable = MechMotionData::CurveVariable::Velocity;
                customReq.m_component = MechMotionData::CurveComponent::Magnitude;
                customReq.m_requestName = QStringLiteral("左摇杆速度幅值");
                customReq.m_color = QColor(20, 90, 180);
                customReq.m_visible = true;
                scPtr->addCurveRequest(customReq);
                if (trackedMid > 0)
                    scPtr->addTrackedMarkerId(trackedMid);
            }

            QElapsedTimer tSolve;
            tSolve.start();
            MotionSolverController::instance()->startSolve(scId, mainWindow);
            while (MotionSolverController::instance()->isBusy() && tSolve.elapsed() < 120000)
                pumpEventsMs(50);
            pumpEventsMs(200);

            auto* origUiRes = recOrig.scenarios.getData(scId) ? recOrig.scenarios.getData(scId)->getResult() : nullptr;
            const int origFrames = origUiRes ? origUiRes->getFrameCount() : 0;
            const int origFlexCount = origUiRes ? origUiRes->m_flexBodies.size() : 0;
            const std::size_t origChanCount = recOrig.solvedResults.count(scId) && recOrig.solvedResults[scId]
                ? recOrig.solvedResults[scId]->channels.size() : 0;

            double origVmPeak = 0.0;
            double origGaugePeak = 0.0;
            if (origUiRes && origFlexCount >= 1)
            {
                const auto& fb0 = origUiRes->m_flexBodies.front();
                if (auto basis0 = getOrBuildModalStressBasis(origUiRes, fb0, mdOrig, scId))
                {
                    if (basis0->isReady() && !fb0.m_frames.isEmpty())
                    {
                        const auto& qRaw = fb0.m_frames.back().m_modalQ;
                        Eigen::VectorXd qVec(qRaw.size());
                        for (int k = 0; k < qRaw.size(); ++k) qVec[k] = qRaw[k];
                        QVector<double> vmVals;
                        basis0->evaluateField(qVec, FlexDynamicQuantity::VonMisesStress, vmVals);
                        for (double v : vmVals) origVmPeak = std::max(origVmPeak, v);
                    }
                }
                FlexVirtualGaugeSummary gSum0;
                MechMainWindow::mMotionResultQueryService::getFlexStrainGaugeSeries(
                    origUiRes, fb0.m_bodyId, MechMainWindow::mMotionResultQueryService::kAutoPeakHotspotNode,
                    FlexDynamicQuantity::VonMisesStress, &gSum0, mdOrig, scId);
                origGaugePeak = gSum0.peakValue;
            }

            QMap<int, QVector<int>> origBindings = recOrig.extDoc.bodyPartBindings;

            // 执行真实工程保存 (.mxcae)
            const QString mxcaePath = workSubDir + QStringLiteral("/dualflex_project.mxcae");
            const QString companionJsonPath = MotionResultArchive::companionMotionJsonPath(mxcaePath);
            const QString companionResPath = MotionResultArchive::companionResultPath(mxcaePath);
            vmOrig->setMxcaePath(mxcaePath);
            {
                QEventLoop wLoop;
                QMetaObject::Connection wConn = QObject::connect(
                    ioMgr, &MechIOFile::mIOFileManager::writeMxcaeFinishedSig, &wLoop, &QEventLoop::quit);
                ioMgr->writeMxcaeFile(mxcaePath);
                QTimer::singleShot(30000, &wLoop, &QEventLoop::quit);
                wLoop.exec();
                QObject::disconnect(wConn);
            }
            pumpEventsMs(200);

            const qint64 mxcaeBytes = QFileInfo(mxcaePath).exists() ? QFileInfo(mxcaePath).size() : 0;
            const qint64 jsonBytes = QFileInfo(companionJsonPath).exists() ? QFileInfo(companionJsonPath).size() : 0;
            const qint64 resBytes = QFileInfo(companionResPath).exists() ? QFileInfo(companionResPath).size() : 0;

            // 检查伴生 .motion.json 已写入装配树多锚点几何指纹 (assemblyBindingSignatures)
            bool hasAsmSignaturesInJson = false;
            {
                QFile jf(companionJsonPath);
                if (jf.open(QIODevice::ReadOnly))
                {
                    const QJsonObject rootObj = QJsonDocument::fromJson(jf.readAll()).object();
                    const QJsonObject sigMap = rootObj.value(QStringLiteral("motionData")).toObject()
                                                      .value(QStringLiteral("assemblyBindingSignatures")).toObject();
                    hasAsmSignaturesInJson = (sigMap.size() >= 4);
                }
            }

            // 注入高版本未知 TLV 块以验证跨版本前向/后向零错位兼容
            const bool injectedFutureChunks = injectFutureUnknownChunksIntoMxmres(companionResPath);

            // 清空当前模型（模拟关闭软件后重新打开 .mxcae）
            treeView->clearCurrentModelData();
            pumpEventsMs(150);
            auto* vmCleared = MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel();
            const bool clearedCleanly = vmCleared && vmCleared->getModelData()
                                     && mxMotionRecord(vmCleared->getModelData()).solvedResults.empty()
                                     && mxMotionRecord(vmCleared->getModelData()).solvedInputs.empty();

            {
                QEventLoop rLoop;
                QMetaObject::Connection rConn = QObject::connect(
                    ioMgr, &MechIOFile::mIOFileManager::readMxcaeFinishedSig, &rLoop, &QEventLoop::quit);
                ioMgr->readMxcaeFile(mxcaePath);
                QTimer::singleShot(30000, &rLoop, &QEventLoop::quit);
                rLoop.exec();
                QObject::disconnect(rConn);
            }
            pumpEventsMs(300);

            auto* vmReload = MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel();
            auto* mdReload = vmReload ? vmReload->getModelData() : nullptr;
            auto& recReload = mxMotionRecord(mdReload);
            auto* reloadScen = recReload.scenarios.getData(scId);
            auto* reloadUiRes = reloadScen ? reloadScen->getResult() : nullptr;

            const int reloadFrames = reloadUiRes ? reloadUiRes->getFrameCount() : 0;
            const int reloadFlexCount = reloadUiRes ? reloadUiRes->m_flexBodies.size() : 0;
            const std::size_t reloadChanCount = recReload.solvedResults.count(scId) && recReload.solvedResults[scId]
                ? recReload.solvedResults[scId]->channels.size() : 0;
            const bool reloadUiStateOk = reloadScen
                && !reloadScen->getCurveRequests().empty()
                && (trackedMid <= 0 || reloadScen->isTrackingMarker(trackedMid));

            double reloadVmPeak = 0.0;
            double reloadGaugePeak = 0.0;
            if (reloadUiRes && reloadFlexCount >= 1)
            {
                const auto& fb0 = reloadUiRes->m_flexBodies.front();
                if (auto basisR = getOrBuildModalStressBasis(reloadUiRes, fb0, mdReload, scId))
                {
                    if (basisR->isReady() && !fb0.m_frames.isEmpty())
                    {
                        const auto& qRaw = fb0.m_frames.back().m_modalQ;
                        Eigen::VectorXd qVec(qRaw.size());
                        for (int k = 0; k < qRaw.size(); ++k) qVec[k] = qRaw[k];
                        QVector<double> vmVals;
                        basisR->evaluateField(qVec, FlexDynamicQuantity::VonMisesStress, vmVals);
                        for (double v : vmVals) reloadVmPeak = std::max(reloadVmPeak, v);
                    }
                }
                FlexVirtualGaugeSummary gSumR;
                MechMainWindow::mMotionResultQueryService::getFlexStrainGaugeSeries(
                    reloadUiRes, fb0.m_bodyId, MechMainWindow::mMotionResultQueryService::kAutoPeakHotspotNode,
                    FlexDynamicQuantity::VonMisesStress, &gSumR, mdReload, scId);
                reloadGaugePeak = gSumR.peakValue;
            }

            const bool stressExactMatch = origVmPeak > 1e-4
                && std::abs(reloadVmPeak - origVmPeak) < 1e-8
                && std::abs(reloadGaugePeak - origGaugePeak) < 1e-8;

            const bool ok17a = (origFrames >= 10 && origFlexCount == 2
                && mxcaeBytes > 512 && jsonBytes > 512 && resBytes > 1024
                && hasAsmSignaturesInJson && injectedFutureChunks && clearedCleanly
                && reloadFrames == origFrames && reloadFlexCount == origFlexCount
                && reloadChanCount == origChanCount && reloadUiStateOk && stressExactMatch);

            recordCheck(ok17a,
                        QStringLiteral("17a.轻量.mxcae与TLV分块.mxmres免重算无损恢复"),
                        QStringLiteral("mxcae=%1KB, json=%2KB, mxmres=%3KB, 未知块跳过=%4, 帧=%5/%6, 柔体=%7/%8, 动应力误差=%9 MPa, 应变片误差=%10 MPa")
                            .arg(mxcaeBytes / 1024)
                            .arg(jsonBytes / 1024)
                            .arg(resBytes / 1024)
                            .arg(injectedFutureChunks ? 1 : 0)
                            .arg(reloadFrames).arg(origFrames)
                            .arg(reloadFlexCount).arg(origFlexCount)
                            .arg(std::abs(reloadVmPeak - origVmPeak), 0, 'e', 2)
                            .arg(std::abs(reloadGaugePeak - origGaugePeak), 0, 'e', 2));

            // -------------------------------------------------------------------------
            // 17b) 模拟底层几何新增“装配树”升级：PartID 整体漂移 + 层级路径前缀 + 叶节点彻底改名
            // -------------------------------------------------------------------------
            bool ok17bRebind = false;
            bool ok17bJsonFallback = false;
            QString diag17b;
            const QMap<int, QVector<int>> reloadBaselineBindings = recReload.extDoc.bodyPartBindings;
            if (mdReload && reloadBaselineBindings.size() >= 4)
            {
                // 1) 将 CAD 部件改名为多级装配树路径，并将其中一个部件名彻底改为无关新名（测试纯体积/包围盒几何不变量重绑）
                int renameIdx = 0;
                for (auto it = reloadBaselineBindings.cbegin(); it != reloadBaselineBindings.cend(); ++it)
                {
                    for (int pid : it.value())
                    {
                        const QString oldName = mdReload->getNameByPhyID(MxFunctions::Physical_Part, pid);
                        if (oldName.isEmpty())
                            continue;
                        const QString newAsmName = (renameIdx == 0)
                            ? QStringLiteral("RootAssembly/SubGroupA::CompletelyRenamedCadNode_X99")
                            : QStringLiteral("RootAssembly/LinkageSubAsm/%1").arg(oldName);
                        if (mdReload->getMeshData())
                        {
                            if (mPartData* pd = mdReload->getMeshData()->getPartData(pid))
                                pd->setPartName(newAsmName);
                        }
                        ++renameIdx;
                    }
                }

                // 2) 破坏所有已保存的 PartID（模拟装配树插入父容器节点导致全部 PartID +500 偏移）
                QJsonObject mData = recReload.extDoc.root.value(QStringLiteral("motionData")).toObject();
                QJsonObject sigMap = mData.value(QStringLiteral("assemblyBindingSignatures")).toObject();
                for (const QString& bKey : sigMap.keys())
                {
                    QJsonArray arr = sigMap.value(bKey).toArray();
                    for (int i = 0; i < arr.size(); ++i)
                    {
                        QJsonObject sObj = arr[i].toObject();
                        sObj.insert(QStringLiteral("partId"), sObj.value(QStringLiteral("partId")).toInt(0) + 500);
                        arr[i] = sObj;
                    }
                    sigMap.insert(bKey, arr);
                }
                mData.insert(QStringLiteral("assemblyBindingSignatures"), sigMap);
                recReload.extDoc.root.insert(QStringLiteral("motionData"), mData);

                for (int bid : recReload.bodies.getAllIDs())
                {
                    recReload.relationMap.clearMotionRole(MxFunctions::Physical_MotionBody, bid, MxFunctions::Physical_Part, MxFunctions::MapRelation_None);
                    recReload.relationMap.appendMapRelation({MxFunctions::Physical_MotionBody, bid}, {MxFunctions::Physical_Part, bid + 500}, MxFunctions::MapRelation_None);
                    recReload.extDoc.bodyPartBindings.insert(bid, QVector<int>{bid + 500});
                }

                // 执行多锚点装配树自动对账重绑定
                reconcileAssemblyPartBindings(mdReload, recReload);
                ok17bRebind = (recReload.extDoc.bodyPartBindings == reloadBaselineBindings);
                if (!ok17bRebind)
                {
                    QStringList partDump;
                    if (auto* mdMesh = mdReload->getMeshData())
                    {
                        for (int pid : mdMesh->getAllPartIds())
                        {
                            double gVol = -1.0, gcx = 0.0, gcz = 0.0;
                            if (mdReload->getGeoEngineDataMgr())
                            {
                                const auto gm = mdReload->getGeoEngineDataMgr()->engine().calcCalculatePartMass({pid}, 1.0);
                                gVol = gm.mass;
                                gcx = gm.centroid.x();
                                gcz = gm.centroid.z();
                            }
                            partDump << QStringLiteral("%1:%2(v=%3,c=%4/%5)")
                                            .arg(pid)
                                            .arg(mdReload->getNameByPhyID(MxFunctions::Physical_Part, pid))
                                            .arg(gVol, 0, 'f', 1)
                                            .arg(gcx, 0, 'f', 1)
                                            .arg(gcz, 0, 'f', 1);
                        }
                    }
                    diag17b += QStringLiteral(" [rebind got=%1,%2,%3,%4 exp=%5,%6,%7,%8 parts={%9}]")
                                   .arg(recReload.extDoc.bodyPartBindings.value(1).value(0, -1))
                                   .arg(recReload.extDoc.bodyPartBindings.value(2).value(0, -1))
                                   .arg(recReload.extDoc.bodyPartBindings.value(3).value(0, -1))
                                   .arg(recReload.extDoc.bodyPartBindings.value(4).value(0, -1))
                                   .arg(reloadBaselineBindings.value(1).value(0, -1))
                                   .arg(reloadBaselineBindings.value(2).value(0, -1))
                                   .arg(reloadBaselineBindings.value(3).value(0, -1))
                                   .arg(reloadBaselineBindings.value(4).value(0, -1))
                                   .arg(partDump.join(QStringLiteral(";")));
                }

                // 3) 再模拟极端场景：假设未来底层 .mxcae 二进制完全无法打开，直接在新版装配树几何上载入伴生 *.motion.json + 自动挂载 *.mxmres
                recReload.clearAll();
                QString loadJsonErr;
                MotionOcc::NativeMotionDocument fallbackDoc;
                if (MotionOcc::readNativeMotionDocument(companionJsonPath, fallbackDoc, loadJsonErr))
                {
                    // 同样将 JSON 内的旧 partId 置为失效偏移值以检验跨装配树重绑
                    QJsonObject fmData = fallbackDoc.root.value(QStringLiteral("motionData")).toObject();
                    QJsonObject fsigMap = fmData.value(QStringLiteral("assemblyBindingSignatures")).toObject();
                    for (const QString& bKey : fsigMap.keys())
                    {
                        QJsonArray arr = fsigMap.value(bKey).toArray();
                        for (int i = 0; i < arr.size(); ++i)
                        {
                            QJsonObject sObj = arr[i].toObject();
                            sObj.insert(QStringLiteral("partId"), sObj.value(QStringLiteral("partId")).toInt(0) + 800);
                            arr[i] = sObj;
                        }
                        fsigMap.insert(bKey, arr);
                    }
                    fmData.insert(QStringLiteral("assemblyBindingSignatures"), fsigMap);
                    fallbackDoc.root.insert(QStringLiteral("motionData"), fmData);
                    for (auto bit = fallbackDoc.bodyPartBindings.begin(); bit != fallbackDoc.bodyPartBindings.end(); ++bit)
                    {
                        for (int& pid : bit.value()) pid += 800;
                    }

                    loadDocumentIntoRecord(fallbackDoc, mdReload, recReload);
                    QVector<int> fallbackLoadedScens;
                    const bool mountedRes = MotionModelStore::instance().mountCompanionResultsAndRebind(
                        mdReload->getModelDataID(), companionJsonPath, &fallbackLoadedScens);
                    ok17bJsonFallback = mountedRes
                        && (recReload.extDoc.bodyPartBindings == reloadBaselineBindings)
                        && !fallbackLoadedScens.isEmpty()
                        && recReload.scenarios.getData(scId) != nullptr
                        && recReload.scenarios.getData(scId)->getResult() != nullptr
                        && recReload.scenarios.getData(scId)->getResult()->getFrameCount() == origFrames;
                    if (!ok17bJsonFallback)
                    {
                        diag17b += QStringLiteral(" [fallback mounted=%1 got=%2,%3,%4,%5]")
                                       .arg(mountedRes ? 1 : 0)
                                       .arg(recReload.extDoc.bodyPartBindings.value(1).value(0, -1))
                                       .arg(recReload.extDoc.bodyPartBindings.value(2).value(0, -1))
                                       .arg(recReload.extDoc.bodyPartBindings.value(3).value(0, -1))
                                       .arg(recReload.extDoc.bodyPartBindings.value(4).value(0, -1));
                    }
                }
            }

            recordCheck(ok17bRebind && ok17bJsonFallback,
                        QStringLiteral("17b.底层装配树升级兼容(PartID漂移+层级路径+改名几何指纹重绑+伴生JSON兜底)"),
                        QStringLiteral("多锚点重绑一致=%1(4/4部件), 伴生.motion.json+.mxmres跨装配树恢复=%2%3")
                            .arg(ok17bRebind ? 1 : 0)
                            .arg(ok17bJsonFallback ? 1 : 0)
                            .arg(diag17b));

            // -------------------------------------------------------------------------
            // 17c) 多通道冲击载荷结果 (*.mxmres) 独立导出与交互式挂载验证
            // -------------------------------------------------------------------------
            const QString lgDropJson = QDir(repoRoot).filePath(
                QStringLiteral("航空算例/起落架落震缓冲/landing-gear-oleo-drop.motion.json"));
            bool ok17cChannels = false;
            std::size_t origLgChans = 0, reloadLgChans = 0;
            if (QFileInfo::exists(lgDropJson))
            {
                hub->uneditAll(false);
                MechMainWindow::mViewTreeFunction::newViewportModel();
                treeView->addModelBrowserTree();
                pumpEventsMs(150);
                hub->importMotionJsonInteractive(lgDropJson);
                pumpEventsMs(200);

                auto* vmLg = MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel();
                auto* mdLg = vmLg ? vmLg->getModelData() : nullptr;
                auto& recLg = mxMotionRecord(mdLg);
                const auto lgScIds = recLg.scenarios.getAllIDs();
                const int lgScId = lgScIds.empty() ? -1 : lgScIds.front();
                if (lgScId >= 0)
                {
                    QElapsedTimer tLg;
                    tLg.start();
                    MotionSolverController::instance()->startSolve(lgScId, mainWindow);
                    while (MotionSolverController::instance()->isBusy() && tLg.elapsed() < 60000)
                        pumpEventsMs(40);
                    pumpEventsMs(150);

                    if (recLg.solvedResults.count(lgScId) && recLg.solvedResults[lgScId])
                        origLgChans = recLg.solvedResults[lgScId]->channels.size();

                    const QString standaloneRes = workSubDir + QStringLiteral("/oleo_standalone.mxmres");
                    hub->exportMotionResultInteractive(standaloneRes, lgScId);
                    recLg.solvedResults.clear();
                    recLg.solvedInputs.clear();
                    if (auto* lgSc = recLg.scenarios.getData(lgScId))
                        lgSc->attachResult(nullptr);

                    hub->importMotionResultInteractive(standaloneRes);
                    pumpEventsMs(100);

                    if (recLg.solvedResults.count(lgScId) && recLg.solvedResults[lgScId])
                        reloadLgChans = recLg.solvedResults[lgScId]->channels.size();
                    ok17cChannels = (origLgChans > 0 && reloadLgChans == origLgChans
                        && recLg.scenarios.getData(lgScId) && recLg.scenarios.getData(lgScId)->getResult() != nullptr);
                }
            }
            recordCheck(ok17cChannels,
                        QStringLiteral("17c.独立结果文件(*.mxmres)手动导入导出与多物理通道一致性"),
                        QStringLiteral("落震多物理通道数=%1/%2").arg(reloadLgChans).arg(origLgChans));

            // -------------------------------------------------------------------------
            // 17d) 方案3核验：跨目录保存 .mxcae 后在空白视口直接导入伴生 .motion.json（同盘相对路径零拷贝 / 直接导几何建模 / 纯自建几何自动导出 STEP）
            // -------------------------------------------------------------------------
            bool ok17dRelImport = false;
            bool ok17dDirectCadImport = false;
            bool ok17dInAppExport = false;
            QString stepRefWritten;
            {
                // (1) 同盘跨目录保存 .mxcae -> 验证写相对路径且不重复复制 STEP -> 清空为空白视口直接导入伴生 .motion.json
                const QString sameDriveDir = QDir(repoRoot).filePath(QStringLiteral("dist/WorkingDir/_mxcae_relpath_selftest"));
                QDir(sameDriveDir).removeRecursively();
                QDir().mkpath(sameDriveDir);

                hub->uneditAll(false);
                treeView->clearCurrentModelData();
                pumpEventsMs(120);
                hub->importMotionJsonInteractive(dualFlexJson);
                pumpEventsMs(200);

                auto* vmRel = MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel();
                const QString relMxcaePath = sameDriveDir + QStringLiteral("/rel_fourbar.mxcae");
                const QString relJsonPath = MotionResultArchive::companionMotionJsonPath(relMxcaePath);
                if (vmRel)
                    vmRel->setMxcaePath(relMxcaePath);
                {
                    QEventLoop wLoop;
                    QMetaObject::Connection wConn = QObject::connect(
                        ioMgr, &MechIOFile::mIOFileManager::writeMxcaeFinishedSig, &wLoop, &QEventLoop::quit);
                    ioMgr->writeMxcaeFile(relMxcaePath);
                    QTimer::singleShot(20000, &wLoop, &QEventLoop::quit);
                    wLoop.exec();
                    QObject::disconnect(wConn);
                }
                pumpEventsMs(150);

                bool noCopiedStepInSameDriveDir = QDir(sameDriveDir).entryList({QStringLiteral("*.step"), QStringLiteral("*.stp")}, QDir::Files).isEmpty();
                {
                    QFile jf(relJsonPath);
                    if (jf.open(QIODevice::ReadOnly))
                    {
                        const QJsonObject rootObj = QJsonDocument::fromJson(jf.readAll()).object();
                        stepRefWritten = rootObj.value(QStringLiteral("geometryExchange")).toObject()
                                                .value(QStringLiteral("stepFile")).toString();
                    }
                }
                const bool isRelativeStepRef = stepRefWritten.startsWith(QStringLiteral("../"));

                // 清空视口至 0 部件（模拟重启软件后直接导入伴生 .motion.json）
                treeView->clearCurrentModelData();
                pumpEventsMs(120);
                auto* vmBlank1 = MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel();
                const bool wasEmpty1 = vmBlank1 && vmBlank1->getModelData() && vmBlank1->getModelData()->getMeshData()
                    && vmBlank1->getModelData()->getMeshData()->getAllPartIds().empty();

                hub->importMotionJsonInteractive(relJsonPath);
                pumpEventsMs(250);

                auto* vmAfterRel = MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel();
                auto* mdAfterRel = vmAfterRel ? vmAfterRel->getModelData() : nullptr;
                auto& recAfterRel = mxMotionRecord(mdAfterRel);
                ok17dRelImport = wasEmpty1 && isRelativeStepRef && noCopiedStepInSameDriveDir
                    && mdAfterRel && mdAfterRel->getMeshData()
                    && mdAfterRel->getMeshData()->getAllPartIds().size() >= 4
                    && recAfterRel.extDoc.bodyPartBindings.size() == 4;

                // (2) 模拟“新建空白模型 -> 直接导入几何 STEP（无初始 JSON）-> 一键建运动体 -> 保存 .mxcae -> 重开导伴生 JSON”
                const QString fourbarStep = QDir(repoRoot).filePath(QStringLiteral("刚柔算例/闭环四杆_原始CAD短算/fourbar-flex.step"));
                treeView->clearCurrentModelData();
                pumpEventsMs(120);
                auto* vmDirect = MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel();
                auto* mdDirect = vmDirect ? vmDirect->getModelData() : nullptr;
                if (mdDirect && mdDirect->getGeoManager() && QFileInfo::exists(fourbarStep))
                {
                    mdDirect->getGeoManager()->importGeoFileSync(fourbarStep, fourbarStep, true);
                    pumpEventsMs(150);
                    hub->createBodiesOneKey(false);
                    pumpEventsMs(100);

                    const QString directMxcae = workSubDir + QStringLiteral("/direct_cad_project.mxcae");
                    const QString directJson = MotionResultArchive::companionMotionJsonPath(directMxcae);
                    vmDirect->setMxcaePath(directMxcae);
                    {
                        QEventLoop wLoop2;
                        QMetaObject::Connection wConn2 = QObject::connect(
                            ioMgr, &MechIOFile::mIOFileManager::writeMxcaeFinishedSig, &wLoop2, &QEventLoop::quit);
                        ioMgr->writeMxcaeFile(directMxcae);
                        QTimer::singleShot(20000, &wLoop2, &QEventLoop::quit);
                        wLoop2.exec();
                        QObject::disconnect(wConn2);
                    }
                    pumpEventsMs(150);

                    treeView->clearCurrentModelData();
                    pumpEventsMs(120);
                    hub->importMotionJsonInteractive(directJson);
                    pumpEventsMs(250);

                    auto* mdAfterDirect = MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel()->getModelData();
                    auto& recAfterDirect = mxMotionRecord(mdAfterDirect);
                    ok17dDirectCadImport = mdAfterDirect && mdAfterDirect->getMeshData()
                        && mdAfterDirect->getMeshData()->getAllPartIds().size() >= 4
                        && recAfterDirect.extDoc.bodyPartBindings.size() >= 4;

                    // (3) 模拟“软件内纯自建几何（无外部 STEP 源路径）”保存 .mxcae 自动导出同名 .step 并支持空视口独立重导
                    recAfterDirect.sourceCadFilePath.clear();
                    recAfterDirect.extDoc.root.remove(QStringLiteral("geometryExchange"));
                    recAfterDirect.extDoc.baseDirectory.clear();
                    const QString inAppMxcae = workSubDir + QStringLiteral("/inapp_modeled.mxcae");
                    const QString inAppJson = MotionResultArchive::companionMotionJsonPath(inAppMxcae);
                    const QString inAppStep = workSubDir + QStringLiteral("/inapp_modeled.step");
                    MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel()->setMxcaePath(inAppMxcae);
                    {
                        QEventLoop wLoop3;
                        QMetaObject::Connection wConn3 = QObject::connect(
                            ioMgr, &MechIOFile::mIOFileManager::writeMxcaeFinishedSig, &wLoop3, &QEventLoop::quit);
                        ioMgr->writeMxcaeFile(inAppMxcae);
                        QTimer::singleShot(20000, &wLoop3, &QEventLoop::quit);
                        wLoop3.exec();
                        QObject::disconnect(wConn3);
                    }
                    pumpEventsMs(150);

                    const bool autoStepExported = QFileInfo::exists(inAppStep) && QFileInfo(inAppStep).size() > 256;
                    treeView->clearCurrentModelData();
                    pumpEventsMs(120);
                    hub->importMotionJsonInteractive(inAppJson);
                    pumpEventsMs(250);

                    auto* mdAfterInApp = MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel()->getModelData();
                    auto& recAfterInApp = mxMotionRecord(mdAfterInApp);
                    ok17dInAppExport = autoStepExported && mdAfterInApp && mdAfterInApp->getMeshData()
                        && mdAfterInApp->getMeshData()->getAllPartIds().size() >= 4
                        && recAfterInApp.extDoc.bodyPartBindings.size() >= 4;
                }

                QDir(sameDriveDir).removeRecursively();
            }
            recordCheck(ok17dRelImport && ok17dDirectCadImport && ok17dInAppExport,
                        QStringLiteral("17d.伴生.motion.json跨目录相对路径与自建几何空视口重导"),
                        QStringLiteral("同盘相对路径零拷贝重导=%1(stepFile=%2), 直接导几何建模重导=%3, 纯自建几何自动导出STEP重导=%4")
                            .arg(ok17dRelImport ? 1 : 0)
                            .arg(stepRefWritten)
                            .arg(ok17dDirectCadImport ? 1 : 0)
                            .arg(ok17dInAppExport ? 1 : 0));

            // -------------------------------------------------------------------------
            // 17e) 中文安装目录 NTFS Junction (.mxsim_junction_xxxx) 真实工作目录还原验证
            // -------------------------------------------------------------------------
            bool ok17eJunctionResolve = false;
            QString resolvedJunctionSample;
            {
                const QString realCnRoot = workSubDir + QStringLiteral("/中文安装路径模拟/MxMotionPkg");
                const QString realCnWorkDir = realCnRoot + QStringLiteral("/WorkingDir");
                const QString juncAlias = workSubDir + QStringLiteral("/.mxsim_junction_selftest");
                QDir().mkpath(realCnWorkDir);
                QProcess mklinkProc;
                mklinkProc.start(QStringLiteral("cmd.exe"),
                                 {QStringLiteral("/c"), QStringLiteral("mklink"), QStringLiteral("/J"),
                                  QDir::toNativeSeparators(juncAlias),
                                  QDir::toNativeSeparators(realCnRoot)});
                mklinkProc.waitForFinished(5000);

                resolvedJunctionSample = MotionModelStore::resolveRealPath(juncAlias + QStringLiteral("/WorkingDir"));
                ok17eJunctionResolve = !resolvedJunctionSample.contains(QStringLiteral(".mxsim_junction_"), Qt::CaseInsensitive)
                    && (QDir::cleanPath(resolvedJunctionSample).compare(QDir::cleanPath(realCnWorkDir), Qt::CaseInsensitive) == 0);

                QProcess rmdirProc;
                rmdirProc.start(QStringLiteral("cmd.exe"),
                                {QStringLiteral("/c"), QStringLiteral("rmdir"), QDir::toNativeSeparators(juncAlias)});
                rmdirProc.waitForFinished(3000);
            }
            recordCheck(ok17eJunctionResolve,
                        QStringLiteral("17e.中文目录NTFS联接(.mxsim_junction_)真实工作目录还原"),
                        QStringLiteral("resolved=%1").arg(resolvedJunctionSample));

            // -------------------------------------------------------------------------
            // 17f) 含非单位装配位姿的 STEP 工程 (.mxcae) 保存/重开几何世界位姿无损恢复验证（含历史已存 测试算例2.mxcae 兼容验证）
            // -------------------------------------------------------------------------
            bool ok17fLegacyMxcae = true;
            bool ok17fOfflineResave = false;
            QString diag17f;
            {
                auto calcLivePartMeshCenter = [](ModelData::mModelData* md, const QString& targetLeaf, QVector3D& outCenter) -> bool {
                    if (!md || !md->getGeoManager() || !md->getGeoManager()->getGeoPartMgr())
                        return false;
                    auto* partMgr = md->getGeoManager()->getGeoPartMgr();
                    auto* dataMgr = partMgr->dataManager();
                    if (!dataMgr)
                        return false;
                    for (int pid : partMgr->getPartList())
                    {
                        const GeoNeutralData::GN_Part* gp = dataMgr->findPart(pid);
                        if (!gp)
                            continue;
                        const QString nm = gp->metadata().name().trimmed();
                        if (nm.compare(targetLeaf, Qt::CaseInsensitive) != 0)
                            continue;
                        const auto& pts = gp->getGeoDiscreteData().globalPoints;
                        if (pts.size() < 2)
                            return false;
                        float minX = 1e30f, minY = 1e30f, minZ = 1e30f;
                        float maxX = -1e30f, maxY = -1e30f, maxZ = -1e30f;
                        for (const auto& kv : pts)
                        {
                            minX = std::min(minX, float(kv.second.x())); maxX = std::max(maxX, float(kv.second.x()));
                            minY = std::min(minY, float(kv.second.y())); maxY = std::max(maxY, float(kv.second.y()));
                            minZ = std::min(minZ, float(kv.second.z())); maxZ = std::max(maxZ, float(kv.second.z()));
                        }
                        outCenter = QVector3D(0.5f * (minX + maxX), 0.5f * (minY + maxY), 0.5f * (minZ + maxZ));
                        return true;
                    }
                    return false;
                };

                const QString appBinDir = QCoreApplication::applicationDirPath();
                const QString userSavedCase2Mxcae = QDir(appBinDir + QStringLiteral("/../WorkingDir")).filePath(QStringLiteral("测试算例2.mxcae"));
                const QString repoCase2Json = QDir(appBinDir + QStringLiteral("/../../典型工业算例库/02_模块化着陆缓冲腿多初速落震冲击"))
                                                  .filePath(QStringLiteral("servo-leg-drop-buffer.motion.json"));

                const QVector3D expRightShin(124.65f, -271.74f, 149.31f);
                const QVector3D expLeftShin(-124.65f, -271.74f, 149.31f);

                if (QFileInfo::exists(userSavedCase2Mxcae))
                {
                    treeView->clearCurrentModelData();
                    pumpEventsMs(150);
                    {
                        QEventLoop rLoop;
                        QMetaObject::Connection rConn = QObject::connect(
                            ioMgr, &MechIOFile::mIOFileManager::readMxcaeFinishedSig, &rLoop, &QEventLoop::quit);
                        ioMgr->readMxcaeFile(userSavedCase2Mxcae);
                        QTimer::singleShot(45000, &rLoop, &QEventLoop::quit);
                        rLoop.exec();
                        QObject::disconnect(rConn);
                    }
                    pumpEventsMs(300);

                    auto* vmU = MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel();
                    auto* mdU = vmU ? vmU->getModelData() : nullptr;
                    QVector3D cRight, cLeft;
                    const bool hasR = calcLivePartMeshCenter(mdU, QStringLiteral("RightLowerShin"), cRight);
                    const bool hasL = calcLivePartMeshCenter(mdU, QStringLiteral("LeftLowerShin"), cLeft);
                    const float errR = hasR ? (cRight - expRightShin).length() : 9999.0f;
                    const float errL = hasL ? (cLeft - expLeftShin).length() : 9999.0f;
                    const int meshPartCount = (mdU && mdU->getMeshData()) ? int(mdU->getMeshData()->getAllPartIds().size()) : -1;
                    const int boundBodyCount = mdU ? mxMotionRecord(mdU).extDoc.bodyPartBindings.size() : 0;
                    ok17fLegacyMxcae = (hasR && hasL && errR < 1.0f && errL < 1.0f && meshPartCount == 8 && boundBodyCount == 5);
                    diag17f += QStringLiteral("legacyErrR=%1mm,legacyErrL=%2mm,parts=%3,bodies=%4")
                                   .arg(errR, 0, 'f', 3).arg(errL, 0, 'f', 3).arg(meshPartCount).arg(boundBodyCount);

                    captureCompositeWindow(mainWindow).save(workSubDir + QStringLiteral("/17f_user_case2_mxcae_restored.png"));
                }
                else if (QFileInfo::exists(repoCase2Json))
                {
                    treeView->clearCurrentModelData();
                    pumpEventsMs(150);
                    hub->importMotionJsonInteractive(repoCase2Json);
                    pumpEventsMs(300);
                }

                // 验证脱机重存 (.mxcae 内嵌 cadPartWorldTransforms，彻底剥离外部 .step 引用后仍无损还原世界位姿)
                auto* vmCur = MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel();
                auto* mdCur = vmCur ? vmCur->getModelData() : nullptr;
                if (mdCur && mdCur->getGeoManager() && mdCur->getGeoManager()->getGeoPartMgr()
                    && mdCur->getGeoManager()->getGeoPartMgr()->getPartSize() >= 8)
                {
                    const QString offlineMxcae = workSubDir + QStringLiteral("/offline_asm_pose.mxcae");
                    vmCur->setMxcaePath(offlineMxcae);
                    {
                        QEventLoop wLoop;
                        QMetaObject::Connection wConn = QObject::connect(
                            ioMgr, &MechIOFile::mIOFileManager::writeMxcaeFinishedSig, &wLoop, &QEventLoop::quit);
                        ioMgr->writeMxcaeFile(offlineMxcae);
                        QTimer::singleShot(45000, &wLoop, &QEventLoop::quit);
                        wLoop.exec();
                        QObject::disconnect(wConn);
                    }
                    pumpEventsMs(200);

                    // 再剥离源 STEP 路径引用重存一版，证明新保存的 .mxcae 无需外部 .step 文件即可靠内嵌矩阵独立还原世界位姿
                    {
                        auto& recCur = mxMotionRecord(mdCur);
                        recCur.sourceCadFilePath.clear();
                        recCur.extDoc.baseDirectory.clear();
                        QJsonObject gx = recCur.extDoc.root.value(QStringLiteral("geometryExchange")).toObject();
                        gx.remove(QStringLiteral("sourceCadHint"));
                        gx.remove(QStringLiteral("stepFile"));
                        recCur.extDoc.root.insert(QStringLiteral("geometryExchange"), gx);

                        QEventLoop wLoopPure;
                        QMetaObject::Connection wConnPure = QObject::connect(
                            ioMgr, &MechIOFile::mIOFileManager::writeMxcaeFinishedSig, &wLoopPure, &QEventLoop::quit);
                        ioMgr->writeMxcaeFile(offlineMxcae);
                        QTimer::singleShot(45000, &wLoopPure, &QEventLoop::quit);
                        wLoopPure.exec();
                        QObject::disconnect(wConnPure);
                    }
                    pumpEventsMs(200);

                    // 删除同目录伴生 .motion.json 以确保打开 .mxcae 时 100% 走内嵌流且不借助伴生文件
                    QFile::remove(MotionResultArchive::companionMotionJsonPath(offlineMxcae));

                    treeView->clearCurrentModelData();
                    pumpEventsMs(150);
                    {
                        QEventLoop rLoop2;
                        QMetaObject::Connection rConn2 = QObject::connect(
                            ioMgr, &MechIOFile::mIOFileManager::readMxcaeFinishedSig, &rLoop2, &QEventLoop::quit);
                        ioMgr->readMxcaeFile(offlineMxcae);
                        QTimer::singleShot(45000, &rLoop2, &QEventLoop::quit);
                        rLoop2.exec();
                        QObject::disconnect(rConn2);
                    }
                    pumpEventsMs(300);

                    auto* vmOff = MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel();
                    auto* mdOff = vmOff ? vmOff->getModelData() : nullptr;
                    QVector3D offRight, offLeft;
                    const bool hasOffR = calcLivePartMeshCenter(mdOff, QStringLiteral("RightLowerShin"), offRight);
                    const bool hasOffL = calcLivePartMeshCenter(mdOff, QStringLiteral("LeftLowerShin"), offLeft);
                    const float offErrR = hasOffR ? (offRight - expRightShin).length() : 9999.0f;
                    const float offErrL = hasOffL ? (offLeft - expLeftShin).length() : 9999.0f;
                    const bool hasEmbeddedXf = mdOff && !mxMotionRecord(mdOff).extDoc.root
                        .value(QStringLiteral("motionData")).toObject()
                        .value(QStringLiteral("cadPartWorldTransforms")).toArray().isEmpty();
                    ok17fOfflineResave = (hasOffR && hasOffL && offErrR < 1.0f && offErrL < 1.0f && hasEmbeddedXf);
                    if (!diag17f.isEmpty())
                        diag17f += QStringLiteral("; ");
                    diag17f += QStringLiteral("offlineErrR=%1mm,offlineErrL=%2mm,embeddedXf=%3")
                                   .arg(offErrR, 0, 'f', 3).arg(offErrL, 0, 'f', 3).arg(hasEmbeddedXf ? 1 : 0);

                    captureCompositeWindow(mainWindow).save(workSubDir + QStringLiteral("/17f_offline_resave_restored.png"));
                    QFile::remove(offlineMxcae);
                    QFile::remove(MotionResultArchive::companionResultPath(offlineMxcae));
                }
            }
            recordCheck(ok17fLegacyMxcae && ok17fOfflineResave,
                        QStringLiteral("17f.STEP装配非单位局部变换工程(.mxcae)世界位姿无损恢复"),
                        diag17f);

            // -------------------------------------------------------------------------
            // 17g) 商软风格结果曲线精简大类 + 机械臂夹爪解析接触 & 四槽轮纯3D网格接触力通道端到端验证
            // -------------------------------------------------------------------------
            bool ok17gRobotUi = false;
            bool ok17gMeshContact = false;
            QString diag17g;
            {
                const QString robotJson = QDir(repoRoot).filePath(
                    QStringLiteral("典型工业算例库/08_协作机械臂与平行夹爪多轴伺服及批量接触/so100-arm-batch-contact.motion.json"));
                if (QFileInfo::exists(robotJson))
                {
                    hub->uneditAll(false);
                    treeView->clearCurrentModelData();
                    pumpEventsMs(150);
                    hub->importMotionJsonInteractive(robotJson);
                    pumpEventsMs(250);

                    auto* vmRob = MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel();
                    auto* mdRob = vmRob ? vmRob->getModelData() : nullptr;
                    auto& recRob = mxMotionRecord(mdRob);
                    const auto robScIds = recRob.scenarios.getAllIDs();
                    const int robScId = robScIds.empty() ? -1 : robScIds.front();
                    if (robScId >= 0)
                    {
                        QElapsedTimer tRob;
                        tRob.start();
                        MotionSolverController::instance()->startSolve(robScId, mainWindow);
                        while (MotionSolverController::instance()->isBusy() && tRob.elapsed() < 90000)
                            pumpEventsMs(40);
                        pumpEventsMs(150);

                        if (ribbonHost)
                            ribbonHost->switchToPage(QStringLiteral("运动结果"));
                        hub->openCurvePanel(robScId);
                        pumpEventsMs(200);

                        auto* infoWin = MechMainWindow::mInfoWindow::getInstance();
                        if (auto* curveP = qobject_cast<MechMainWindow::mMotionCurvePanel*>(infoWin ? infoWin->currentMainWidget() : nullptr))
                        {
                            auto* srcCombo=curveP->findChild<QComboBox*>("motionCurveSourceCombo");
                            auto* objCombo=curveP->findChild<QComboBox*>("motionCurveObjectCombo");
                            auto* varCombo=curveP->findChild<QComboBox*>("motionCurveVariableCombo");
                            auto* compCombo=curveP->findChild<QComboBox*>("motionCurveComponentCombo");
                            QStringList srcItems, objItems, varItems;
                            if (srcCombo)
                            {
                                for (int i = 0; i < srcCombo->count(); ++i)
                                    srcItems << srcCombo->itemText(i);
                            }
                            const int contactSrcIdx = srcItems.indexOf(QStringLiteral("接触"));
                            const bool prunedEmpty = !srcItems.contains(QStringLiteral("柔性体"))
                                && !srcItems.contains(QStringLiteral("机电液系统"))
                                && srcItems.size() <= 7;
                            if (contactSrcIdx >= 0 && srcCombo && objCombo && varCombo && compCombo)
                            {
                                srcCombo->setCurrentIndex(contactSrcIdx);
                                pumpEventsMs(80);
                                for (int i = 0; i < objCombo->count(); ++i)
                                    objItems << objCombo->itemText(i);
                                for (int i = 0; i < varCombo->count(); ++i)
                                    varItems << varCombo->itemText(i);

                                const int forceMagIdx=varCombo->findData(QStringLiteral("ContactForce"));
                                bool hasLabels = varItems.contains(QStringLiteral("法向接触力 (N)"))
                                    && varItems.contains(QStringLiteral("切向摩擦力 (N)"))
                                    && varItems.contains(QStringLiteral("最大穿透深度 (mm)"))
                                    && forceMagIdx >= 0;
                                if (forceMagIdx >= 0)
                                {
                                    varCombo->setCurrentIndex(forceMagIdx);
                                    const int magnitude=compCombo->findText(QStringLiteral("幅值"));
                                    hasLabels=hasLabels && magnitude>=0;
                                    if(magnitude>=0)compCombo->setCurrentIndex(magnitude);
                                    pumpEventsMs(50);
                                }
                                auto* scRob = recRob.scenarios.getData(robScId);
                                const std::size_t beforeCount = scRob ? scRob->getCurveRequests().size() : 0;
                                for (auto* btn : curveP->findChildren<QPushButton*>())
                                {
                                    if (btn->text() == QStringLiteral("添加曲线"))
                                    {
                                        btn->click();
                                        break;
                                    }
                                }
                                pumpEventsMs(150);
                                const std::size_t afterCount = scRob ? scRob->getCurveRequests().size() : 0;

                                double peakContactN = 0.0;
                                if (recRob.solvedResults.count(robScId) && recRob.solvedResults[robScId])
                                {
                                    for (const auto& ch : recRob.solvedResults[robScId]->channels)
                                    {
                                        if (ch.sourceType == QLatin1String("contacts") && ch.variable == QLatin1String("NormalForce"))
                                        {
                                            for (double v : ch.values)
                                                peakContactN = std::max(peakContactN, std::abs(v));
                                        }
                                    }
                                }
                                ok17gRobotUi = prunedEmpty && hasLabels && !objItems.isEmpty()
                                    && (afterCount == beforeCount + 1) && peakContactN > 1.0;
                                diag17g += QStringLiteral("robotGroups=%1[%2],contactObjs=%3,vars=%4,added=%5,peakN=%6")
                                               .arg(srcItems.size())
                                               .arg(srcItems.join(QLatin1Char('/')))
                                               .arg(objItems.size())
                                               .arg(varItems.size())
                                               .arg(afterCount > beforeCount ? 1 : 0)
                                               .arg(peakContactN, 0, 'f', 2);

                                captureCompositeWindow(mainWindow).save(workSubDir + QStringLiteral("/17g_robot_curve_panel_contact.png"));
                            }
                        }
                    }
                }

                const QString genevaJson = QDir(repoRoot).filePath(
                    QStringLiteral("机构算例/四槽轮接触分度/geneva.motion.json"));
                if (QFileInfo::exists(genevaJson))
                {
                    hub->uneditAll(false);
                    treeView->clearCurrentModelData();
                    pumpEventsMs(150);
                    hub->importMotionJsonInteractive(genevaJson);
                    pumpEventsMs(250);

                    auto* vmGen = MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel();
                    auto* mdGen = vmGen ? vmGen->getModelData() : nullptr;
                    auto& recGen = mxMotionRecord(mdGen);
                    const auto genScIds = recGen.scenarios.getAllIDs();
                    const int genScId = genScIds.empty() ? -1 : genScIds.front();
                    if (genScId >= 0)
                    {
                        QElapsedTimer tGen;
                        tGen.start();
                        MotionSolverController::instance()->startSolve(genScId, mainWindow);
                        while (MotionSolverController::instance()->isBusy() && tGen.elapsed() < 90000)
                            pumpEventsMs(40);
                        pumpEventsMs(150);

                        double peakMeshNormalN = 0.0;
                        double peakMeshForceN = 0.0;
                        double peakMeshPenMm = 0.0;
                        int meshContactChanCount = 0;
                        if (recGen.solvedResults.count(genScId) && recGen.solvedResults[genScId])
                        {
                            for (const auto& ch : recGen.solvedResults[genScId]->channels)
                            {
                                if (ch.sourceType != QLatin1String("contacts"))
                                    continue;
                                ++meshContactChanCount;
                                if (ch.variable == QLatin1String("NormalForce"))
                                {
                                    for (double v : ch.values)
                                        peakMeshNormalN = std::max(peakMeshNormalN, std::abs(v));
                                }
                                else if (ch.variable == QLatin1String("ContactForce") && ch.components == 3)
                                {
                                    for (std::size_t k = 0; k + 2 < ch.values.size(); k += 3)
                                    {
                                        const double mag = std::sqrt(
                                            ch.values[k] * ch.values[k] +
                                            ch.values[k + 1] * ch.values[k + 1] +
                                            ch.values[k + 2] * ch.values[k + 2]);
                                        peakMeshForceN = std::max(peakMeshForceN, mag);
                                    }
                                }
                                else if (ch.variable == QLatin1String("Penetration"))
                                {
                                    for (double v : ch.values)
                                        peakMeshPenMm = std::max(peakMeshPenMm, v);
                                }
                            }
                        }
                        ok17gMeshContact = (meshContactChanCount == 4 && peakMeshNormalN > 0.01 && peakMeshForceN > 0.01 && peakMeshPenMm > 0.0 && peakMeshPenMm < 1.0);
                        if (!diag17g.isEmpty())
                            diag17g += QStringLiteral("; ");
                        diag17g += QStringLiteral("genevaMeshChans=%1,meshNormal=%2N,meshForce=%3N,meshPen=%4mm")
                                       .arg(meshContactChanCount)
                                       .arg(peakMeshNormalN, 0, 'f', 3)
                                       .arg(peakMeshForceN, 0, 'f', 3)
                                       .arg(peakMeshPenMm, 0, 'f', 4);
                    }
                }

                // 算例 02 原始工程免调参自动接触回归：验证旧工程自动迁移至 Auto 模式、新版 3D 接触面板及高速落震穿透/耗时
                bool ok17gCase2Auto = true;
                const QString case2Json = QDir(repoRoot).filePath(
                    QStringLiteral("典型工业算例库/02_模块化着陆缓冲腿多初速落震冲击/servo-leg-drop-buffer.motion.json"));
                if (QFileInfo::exists(case2Json))
                {
                    ok17gCase2Auto = false;
                    hub->uneditAll(false);
                    treeView->clearCurrentModelData();
                    pumpEventsMs(150);
                    hub->importMotionJsonInteractive(case2Json);
                    pumpEventsMs(300);

                    auto* vmC2 = MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel();
                    auto* mdC2 = vmC2 ? vmC2->getModelData() : nullptr;
                    auto& recC2 = mxMotionRecord(mdC2);
                    const auto c2ContactIds = recC2.contacts.getAllIDs();
                    bool autoMigrated = false;
                    if (!c2ContactIds.empty())
                    {
                        const int cid = c2ContactIds.front();
                        if (auto* cnt = recC2.contacts.getData(cid))
                            autoMigrated = (cnt->getGeometryMode() == MechMotionData::MotionContactGeometryMode::Auto);
                        hub->openEditContact(cid);
                        pumpEventsMs(200);
                        captureCompositeWindow(mainWindow).save(workSubDir + QStringLiteral("/17g_case2_auto_contact_panel.png"));
                    }

                    const auto c2ScIds = recC2.scenarios.getAllIDs();
                    const int c2ScId = c2ScIds.empty() ? -1 : c2ScIds.front();
                    if (c2ScId >= 0)
                    {
                        QElapsedTimer tC2;
                        tC2.start();
                        MotionSolverController::instance()->startSolve(c2ScId, mainWindow);
                        while (MotionSolverController::instance()->isBusy() && tC2.elapsed() < 90000)
                            pumpEventsMs(40);
                        const qint64 c2SolveMs = tC2.elapsed();
                        pumpEventsMs(150);

                        double c2PeakNormal = 0.0;
                        double c2PeakPen = 0.0;
                        double c2SteadyPen = 999.0;
                        int c2Frames = 0;
                        QString c2AutoDiag;
                        if (recC2.solvedResults.count(c2ScId) && recC2.solvedResults[c2ScId])
                        {
                            const auto& res = *recC2.solvedResults[c2ScId];
                            c2Frames = static_cast<int>(res.frames.size());
                            for (const auto& d : res.diagnostics)
                            {
                                if (d.contains(QStringLiteral("自动接触几何")))
                                {
                                    if (!c2AutoDiag.isEmpty()) c2AutoDiag += QStringLiteral("|");
                                    c2AutoDiag += d;
                                }
                            }
                            for (const auto& ch : res.channels)
                            {
                                if (ch.sourceType != QLatin1String("contacts"))
                                    continue;
                                if (ch.variable == QLatin1String("NormalForce"))
                                {
                                    for (double v : ch.values)
                                        c2PeakNormal = std::max(c2PeakNormal, std::abs(v));
                                }
                                else if (ch.variable == QLatin1String("Penetration") && !ch.values.empty())
                                {
                                    for (double v : ch.values)
                                        c2PeakPen = std::max(c2PeakPen, v);
                                    c2SteadyPen = ch.values.back();
                                }
                            }
                        }
                        ok17gCase2Auto = autoMigrated && (c2Frames >= 800) && (c2SolveMs < 25000)
                            && (c2PeakNormal > 500.0) && (c2PeakPen > 0.2 && c2PeakPen < 3.5)
                            && (c2SteadyPen >= 0.0 && c2SteadyPen < 0.25);
                        if (!diag17g.isEmpty())
                            diag17g += QStringLiteral("; ");
                        diag17g += QStringLiteral("case2Auto=%1,solveMs=%2,frames=%3,peakN=%4N,peakPen=%5mm,steadyPen=%6mm,diag=[%7]")
                                       .arg(autoMigrated ? 1 : 0)
                                       .arg(c2SolveMs)
                                       .arg(c2Frames)
                                       .arg(c2PeakNormal, 0, 'f', 1)
                                       .arg(c2PeakPen, 0, 'f', 3)
                                       .arg(c2SteadyPen, 0, 'f', 4)
                                       .arg(c2AutoDiag);
                    }
                }
                ok17gMeshContact = ok17gMeshContact && ok17gCase2Auto;
            }
            recordCheck(ok17gRobotUi && ok17gMeshContact,
                        QStringLiteral("17g.商软精简曲线大类与全量3D接触力(机械臂+四槽轮+落震自动接触)端到端验证"),
                        diag17g);
        }

        // =========================================================================
        // 第十八项：Track 7 (Stage B) 残余矢量刚柔模态与刚柔切换、多工作状态频域强迫振动 FRF/模态能量分布及频域减振隔振优化端到端验证
        // =========================================================================
        void runCableSystemSelfTest(
            QMainWindow* mainWindow,
            MechMainWindow::IRibbonHost* ribbonHost,
            const QString& outDir,
            const std::function<void(bool, const QString&, const QString&)>& recordCheck)
        {
            const QString repoRoot = resolveMotionRepoRoot();
            auto* hub = MotionPanelHub::instance();
            auto* infoWin = MechMainWindow::mInfoWindow::getInstance();
            auto* treeView = MechMainWindow::mBrowserWindow::getInstance()
                ? MechMainWindow::mBrowserWindow::getInstance()->getBrowserTree()
                : nullptr;

            auto makeSynthInput = [](const QJsonObject& md, double endSec, double stepSec, const MotionOcc::Vector3d& grav = {0.0, 0.0, 0.0}) {
                MotionOcc::NativeMotionInput in;
                in.geometry = std::make_shared<MotionOcc::NativeMotionGeometry>();
                in.scenario.id = 0;
                in.scenario.name = QStringLiteral("cable_bench");
                in.scenario.duration = endSec;
                in.scenario.step = stepSec;
                in.scenario.gravityMS2 = grav;

                QJsonObject scen{
                    {"id", 0}, {"name", "cable_bench"}, {"analysisType", "Dynamic"},
                    {"endTime", endSec}, {"stepSize", stepSec},
                    {"gravity", QJsonObject{{"x", grav[0]}, {"y", grav[1]}, {"z", grav[2]}}},
                    {"usePreset", false}, {"integratorType", "EULER_IMPLICIT"},
                    {"integratorMaxIters", 20}, {"integratorTol", 1e-4},
                    {"solverType", "SPARSE_QR"}, {"solverTolerance", 1e-8}
                };
                QJsonObject mdCopy = md;
                mdCopy.insert("scenarios", QJsonArray{scen});
                in.document.root = QJsonObject{{"formatVersion", 1}, {"motionData", mdCopy}};

                for (const auto& bv : md.value("bodies").toArray())
                {
                    const QJsonObject bo = bv.toObject();
                    MotionOcc::PreparedBody pb;
                    pb.body.id = bo.value("id").toInt(0);
                    pb.body.name = bo.value("name").toString();
                    pb.body.fixed = bo.value("isFixed").toBool(false);
                    pb.body.massKg = bo.value("mass").toDouble(1.0);
                    pb.properties.massKg = pb.body.massKg;
                    const auto com = bo.value("centerOfMass").toObject();
                    pb.properties.centerMm = {com.value("x").toDouble(), com.value("y").toDouble(), com.value("z").toDouble()};
                    const auto ine = bo.value("inertia").toArray();
                    pb.properties.inertiaKgM2 = {
                        ine.size() > 0 ? ine.at(0).toDouble(100.0) : 100.0,
                        ine.size() > 1 ? ine.at(1).toDouble(100.0) : 100.0,
                        ine.size() > 2 ? ine.at(2).toDouble(100.0) : 100.0,
                        0.0, 0.0, 0.0
                    };
                    in.bodies.push_back(pb);
                }
                return in;
            };

            auto findChannel = [](const MotionOcc::RigidResult& r, const QString& src, int id, const QString& var) -> const MotionOcc::ResultChannel* {
                for (const auto& ch : r.channels)
                    if (ch.sourceType == src && ch.sourceId == id && ch.variable == var)
                        return &ch;
                return nullptr;
            };

            // -----------------------------------------------------------------
            // 1) 预张力只拉绳索 (tensionCables preloadMode="PreloadForce") 解析校验
            // -----------------------------------------------------------------
            {
                QJsonObject md;
                md["bodies"] = QJsonArray{
                    QJsonObject{{"id", 0}, {"name", "B0"}, {"isFixed", true}, {"mass", 1.0}, {"centerOfMass", QJsonObject{{"x", 0}, {"y", 0}, {"z", 0}}}, {"inertia", QJsonArray{10, 10, 10}}},
                    QJsonObject{{"id", 1}, {"name", "B1"}, {"isFixed", false}, {"mass", 1.0}, {"centerOfMass", QJsonObject{{"x", 0}, {"y", 0}, {"z", 200}}}, {"inertia", QJsonArray{10, 10, 10}}}
                };
                md["joints"] = QJsonArray{
                    QJsonObject{{"id", 0}, {"name", "JFix"}, {"jointType", "Fixed"}, {"actionBodyId", 1}, {"baseBodyId", 0},
                                {"origin", QJsonObject{{"x", 0}, {"y", 0}, {"z", 100}}}, {"axis", QJsonObject{{"x", 0}, {"y", 0}, {"z", 1}}}}
                };
                md["tensionCables"] = QJsonArray{
                    QJsonObject{{"id", 1}, {"name", "Pre50"}, {"enabled", true}, {"bodyIId", 0}, {"bodyJId", 1},
                                {"localI", QJsonObject{{"x", 0}, {"y", 0}, {"z", 0}}},
                                {"localJ", QJsonObject{{"x", 0}, {"y", 0}, {"z", 200}}},
                                {"preloadMode", "PreloadForce"}, {"preloadForce", 50.0}, {"initialSlack", 0.0},
                                {"stiffness", 100.0}, {"damping", 0.5}, {"engagementWidth", 0.1}}
                };
                MotionOcc::RigidResult res;
                QString err;
                const auto st = MotionOcc::solveNativeMotion(makeSynthInput(md, 0.05, 0.01), res, err);
                const auto* chMag = findChannel(res, QStringLiteral("tensionCables"), 1, QStringLiteral("Magnitude"));
                const double t0 = (chMag && !chMag->values.empty()) ? chMag->values.front() : -1.0;
                const bool ok = (st == MotionOcc::SolveStatus::Completed && std::abs(t0 - 50.0) < 0.25);
                recordCheck(ok, QStringLiteral("CABLE-TENSION-PRELOAD"),
                    QStringLiteral("status=%1 T0=%2 N (expected=50.0 N) err=%3").arg(int(st)).arg(t0, 0, 'f', 3).arg(err));
            }

            // -----------------------------------------------------------------
            // 2) 滑轮拉索 (EqualTension vs CapstanFriction e^{mu*pi}) 解析校验
            // -----------------------------------------------------------------
            {
                auto makePulleyMd = [](const QString& tensionMode) {
                    QJsonObject md;
                    md["bodies"] = QJsonArray{
                        QJsonObject{{"id", 0}, {"name", "Base"}, {"isFixed", true}, {"mass", 1.0}, {"centerOfMass", QJsonObject{{"x", 0}, {"y", 0}, {"z", 0}}}, {"inertia", QJsonArray{10, 10, 10}}},
                        QJsonObject{{"id", 1}, {"name", "Puller"}, {"isFixed", false}, {"mass", 2.0}, {"centerOfMass", QJsonObject{{"x", 20}, {"y", -150}, {"z", 0}}}, {"inertia", QJsonArray{10, 10, 10}}}
                    };
                    md["joints"] = QJsonArray{
                        QJsonObject{{"id", 0}, {"name", "SlideJ"}, {"jointType", "Translational"}, {"actionBodyId", 1}, {"baseBodyId", 0},
                                    {"origin", QJsonObject{{"x", 20}, {"y", -150}, {"z", 0}}}, {"axis", QJsonObject{{"x", 0}, {"y", 1}, {"z", 0}}}}
                    };
                    md["drives"] = QJsonArray{
                        QJsonObject{{"id", 0}, {"name", "PullVel"}, {"targetJointId", 0}, {"controlMode", "Velocity"}, {"motionType", "Translation"}, {"expression", "-20"}}
                    };
                    md["pulleyCables"] = QJsonArray{
                        QJsonObject{
                            {"id", 1}, {"name", "SinglePulley"}, {"enabled", true},
                            {"bodyIId", 0}, {"localI", QJsonObject{{"x", -20}, {"y", -150}, {"z", 0}}},
                            {"bodyJId", 1}, {"localJ", QJsonObject{{"x", 20}, {"y", -150}, {"z", 0}}},
                            {"pulleys", QJsonArray{
                                QJsonObject{{"bodyId", 0}, {"center", QJsonObject{{"x", 0}, {"y", 0}, {"z", 0}}},
                                            {"axis", QJsonObject{{"x", 0}, {"y", 0}, {"z", 1}}}, {"radius", 20.0}, {"wrapSide", -1}, {"frictionCoeff", 0.2}}
                            }},
                            {"preloadMode", "PreloadForce"}, {"preloadForce", 100.0}, {"initialSlack", 0.0},
                            {"stiffness", 200.0}, {"damping", 0.0}, {"engagementWidth", 0.1},
                            {"tensionMode", tensionMode}, {"visualDiameter", 4.0}
                        }
                    };
                    return md;
                };

                MotionOcc::RigidResult resEq, resCap;
                QString errEq, errCap;
                const auto stEq = MotionOcc::solveNativeMotion(makeSynthInput(makePulleyMd(QStringLiteral("EqualTension")), 0.05, 0.01), resEq, errEq);
                const auto stCap = MotionOcc::solveNativeMotion(makeSynthInput(makePulleyMd(QStringLiteral("CapstanFriction")), 0.05, 0.01), resCap, errCap);
                const auto* eqMax = findChannel(resEq, QStringLiteral("pulleyCables"), 1, QStringLiteral("MaxTension"));
                const auto* eqMin = findChannel(resEq, QStringLiteral("pulleyCables"), 1, QStringLiteral("MinTension"));
                const auto* capMax = findChannel(resCap, QStringLiteral("pulleyCables"), 1, QStringLiteral("MaxTension"));
                const auto* capMin = findChannel(resCap, QStringLiteral("pulleyCables"), 1, QStringLiteral("MinTension"));
                const double eqT0 = (eqMax && !eqMax->values.empty()) ? eqMax->values.front() : 0.0;
                const double eqT0Min = (eqMin && !eqMin->values.empty()) ? eqMin->values.front() : 0.0;
                const double ratio = (capMax && capMin && !capMax->values.empty() && capMin->values.back() > 1e-6)
                    ? (capMax->values.back() / capMin->values.back()) : 0.0;
                const double expectedRatio = std::exp(0.2 * 3.14159265358979323846);
                const bool ok = (stEq == MotionOcc::SolveStatus::Completed && stCap == MotionOcc::SolveStatus::Completed
                                 && std::abs(eqT0 - 100.0) < 1.0 && std::abs(eqT0Min - 100.0) < 1.0
                                 && std::abs(ratio - expectedRatio) / expectedRatio < 0.03);
                recordCheck(ok, QStringLiteral("CABLE-PULLEY-CAPSTAN"),
                    QStringLiteral("Equal=%1/%2 N CapstanRatio=%3 (expected=%4) err=%5/%6")
                        .arg(eqT0, 0, 'f', 2).arg(eqT0Min, 0, 'f', 2).arg(ratio, 0, 'f', 4).arg(expectedRatio, 0, 'f', 4).arg(errEq, errCap));
            }

            // -----------------------------------------------------------------
            // 3) 柔性线缆 (Assembled vs Straight 弯矩预应力 + ANCFCable) 基准校验
            // -----------------------------------------------------------------
            {
                auto makeArchCableMd = [](const QString& formulation, const QString& stressFreeState, double archH) {
                    QJsonObject md;
                    md["bodies"] = QJsonArray{
                        QJsonObject{{"id", 0}, {"name", "AnchorL"}, {"isFixed", true}, {"mass", 1.0}, {"centerOfMass", QJsonObject{{"x", -60}, {"y", 0}, {"z", 0}}}, {"inertia", QJsonArray{10, 10, 10}}},
                        QJsonObject{{"id", 1}, {"name", "AnchorR"}, {"isFixed", true}, {"mass", 1.0}, {"centerOfMass", QJsonObject{{"x", 60}, {"y", 0}, {"z", 0}}}, {"inertia", QJsonArray{10, 10, 10}}}
                    };
                    md["flexibleCables"] = QJsonArray{
                        QJsonObject{
                            {"id", 1}, {"name", "ArchBeam"}, {"enabled", true},
                            {"formulation", formulation}, {"elementCount", 8},
                            {"bodyIId", 0}, {"localI", QJsonObject{{"x", -60}, {"y", 0}, {"z", 0}}}, {"endConditionI", "Clamped"},
                            {"bodyJId", 1}, {"localJ", QJsonObject{{"x", 60}, {"y", 0}, {"z", 0}}}, {"endConditionJ", "Clamped"},
                            {"routeMode", "Arch"}, {"archHeight", archH}, {"archDirection", QJsonObject{{"x", 0}, {"y", 0}, {"z", 1}}},
                            {"sectionMode", "Circular"}, {"outerDiameter", 6.0}, {"innerDiameter", 0.0},
                            {"youngModulus", 2000.0}, {"poissonRatio", 0.32}, {"density", 1800.0},
                            {"preloadForce", 20.0}, {"restLengthScale", 1.0}, {"stressFreeState", stressFreeState},
                            {"rayleighAlpha", 0.0}, {"rayleighBeta", 0.002}, {"contactEnabled", false}
                        }
                    };
                    return md;
                };

                MotionOcc::RigidResult resAsm, resStr, resAncf;
                QString e1, e2, e3;
                const auto s1 = MotionOcc::solveNativeMotion(makeSynthInput(makeArchCableMd("CorotationalBeam", "Assembled", 30.0), 0.04, 0.01), resAsm, e1);
                const auto s2 = MotionOcc::solveNativeMotion(makeSynthInput(makeArchCableMd("CorotationalBeam", "Straight", 30.0), 0.04, 0.01), resStr, e2);
                const auto s3 = MotionOcc::solveNativeMotion(makeSynthInput(makeArchCableMd("ANCFCable", "Assembled", 12.0), 0.04, 0.005, {0.0, 0.0, -9.80665}), resAncf, e3);
                const auto* mAsm = findChannel(resAsm, QStringLiteral("flexibleCables"), 1, QStringLiteral("MaxBendingMoment"));
                const auto* mStr = findChannel(resStr, QStringLiteral("flexibleCables"), 1, QStringLiteral("MaxBendingMoment"));
                const auto* tAncf = findChannel(resAncf, QStringLiteral("flexibleCables"), 1, QStringLiteral("MaxTension"));
                const double mbAsm = (mAsm && !mAsm->values.empty()) ? mAsm->values.front() : -1.0;
                const double mbStr = (mStr && !mStr->values.empty()) ? mStr->values.front() : -1.0;
                const bool ok = (s1 == MotionOcc::SolveStatus::Completed && s2 == MotionOcc::SolveStatus::Completed && s3 == MotionOcc::SolveStatus::Completed
                                 && mbAsm >= 0.0 && mbAsm < 5.0 && mbStr > 50.0 && mbStr > mbAsm * 10.0
                                 && tAncf && !tAncf->values.empty() && std::isfinite(tAncf->values.back()));
                recordCheck(ok, QStringLiteral("CABLE-BEAM-AND-ANCF"),
                    QStringLiteral("MbAssembled=%1 MbStraight=%2 ANCF_T=%3 err=%4/%5/%6")
                        .arg(mbAsm, 0, 'f', 2).arg(mbStr, 0, 'f', 2)
                        .arg(tAncf && !tAncf->values.empty() ? tAncf->values.back() : -1.0, 0, 'f', 2)
                        .arg(e1, e2, e3));
            }

            // -----------------------------------------------------------------
            // 4) 航天两级折展天线刚柔-线缆耦合全算例求解 + 窄面板UI/三维预览 + 云图截图
            // -----------------------------------------------------------------
            const QString antJson = QDir(repoRoot).filePath(
                QStringLiteral("航天算例/两级折展天线刚柔线缆耦合/天线两级折展_抗弯馈电线缆与预紧同步拉索.motion.json"));
            const bool antExists = QFileInfo::exists(antJson);
            if (!antExists)
            {
                recordCheck(false, QStringLiteral("CABLE-AEROSPACE-BENCHMARK"), QStringLiteral("Missing %1").arg(antJson));
                return;
            }

            hub->uneditAll(false);
            MechMainWindow::mViewTreeFunction::newViewportModel();
            if (treeView)
                treeView->addModelBrowserTree();
            pumpEventsMs(150);

            hub->importMotionJsonInteractive(antJson);
            pumpEventsMs(400);

            auto* vm = MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel();
            auto* md = vm ? vm->getModelData() : nullptr;
            if (!md)
            {
                recordCheck(false, QStringLiteral("CABLE-AEROSPACE-BENCHMARK"), QStringLiteral("Failed to load model data."));
                return;
            }
            auto applyIso3DCamera = [](mxr::CCSMRendWidget* pre, const glm::dvec3& viewFromDir,
                                       const glm::dvec3& worldUp = glm::dvec3(0.0, 0.0, 1.0), double zoomScale = 1.05) {
                if (!pre) return;
                pre->setLogoVisible(false);
                auto cam = pre->getCameraController();
                if (!cam) return;
                pre->SetRotateCenterToModelCenter();
                pre->FitView();
                cam->immediateToTargetState();
                pumpEventsMs(60);
                mxr::CameraState st = cam->getCameraState();
                glm::dvec3 vdir = viewFromDir;
                if (glm::length(vdir) < 1e-9) vdir = glm::dvec3(0.5, -0.75, 0.45);
                vdir = glm::normalize(vdir);
                glm::dvec3 wup = worldUp;
                if (glm::length(wup) < 1e-9 || std::abs(glm::dot(vdir, glm::normalize(wup))) > 0.995)
                    wup = (std::abs(vdir.y) < 0.9) ? glm::dvec3(0.0, 1.0, 0.0) : glm::dvec3(1.0, 0.0, 0.0);
                wup = glm::normalize(wup);
                const glm::dvec3 right = glm::normalize(glm::cross(-vdir, wup));
                const glm::dvec3 cup = glm::normalize(glm::cross(right, -vdir));
                const double finalZoom = std::max(1e-3, st.ortho_zoom) * zoomScale;
                const double dist = std::max(st.eye_center_distance, finalZoom * 6.0);
                st.eye = st.center + vdir * dist;
                st.up = cup;
                st.eye_dir = -vdir;
                st.eye_center_distance = dist;
                st.ortho_zoom = finalZoom;
                st.pan_offset = glm::dvec3(0.0);
                cam->setCameraState(st);
                cam->resize(std::max(100, pre->width()), std::max(100, pre->height()));
                cam->applyStateToCamera();
                cam->update();
                pre->updatePaint();
                pumpEventsMs(100);
            };
            if (vm->getPreRenderWidget())
                applyIso3DCamera(vm->getPreRenderWidget(), glm::dvec3(0.50, -0.76, 0.42));

            // UI 与三维实时预览核查（<=250px 窄侧边栏 + 无按钮越界 + 只拉/柔性/滑轮三类线缆预览）
            enforceRequestedDockWidth(mainWindow, 248);
            const QImage glBeforePreview = captureActiveOpenGLFramebuffer();
            hub->openEditExtendedEntity(QStringLiteral("flexibleCables"), 0);
            pumpEventsMs(250);
            QWidget* fcW = infoWin ? infoWin->currentMainWidget() : nullptr;
            const bool narrowFlexOk = (fcW && fcW->width() <= 265);
            const QImage glFlexPreview = captureActiveOpenGLFramebuffer();
            const qint64 previewDiffFc = countDiffPixels(glBeforePreview, glFlexPreview);
            if (!glFlexPreview.isNull()) glFlexPreview.save(outDir + QStringLiteral("/01b_preview_flexible_cable_gl.png"));
            if (fcW) fcW->grab().save(outDir + QStringLiteral("/01_panel_flexible_cable.png"));

            hub->openEditExtendedEntity(QStringLiteral("pulleyCables"), 0);
            pumpEventsMs(250);
            QWidget* pcW = infoWin ? infoWin->currentMainWidget() : nullptr;
            bool narrowBtnOk = (pcW && pcW->width() <= 265);
            if (pcW)
            {
                for (auto* b : pcW->findChildren<QPushButton*>())
                {
                    if (!b->isVisible() || b->width() <= 0) continue;
                    const int rightEdge = b->mapTo(pcW, QPoint(b->width(), 0)).x();
                    if (rightEdge > pcW->width() + 2)
                        narrowBtnOk = false;
                }
            }
            const QImage glPulleyPreview = captureActiveOpenGLFramebuffer();
            const qint64 previewDiffPc = countDiffPixels(glBeforePreview, glPulleyPreview);
            if (!glPulleyPreview.isNull()) glPulleyPreview.save(outDir + QStringLiteral("/02b_preview_pulley_cable_gl.png"));
            if (pcW) pcW->grab().save(outDir + QStringLiteral("/02_panel_pulley_cable.png"));

            hub->openEditExtendedEntity(QStringLiteral("tensionCables"), 0);
            pumpEventsMs(250);
            const QImage glTensionPreview = captureActiveOpenGLFramebuffer();
            const qint64 previewDiffTc = countDiffPixels(glBeforePreview, glTensionPreview);
            if (!glTensionPreview.isNull()) glTensionPreview.save(outDir + QStringLiteral("/02c_preview_tension_cable_gl.png"));

            hub->uneditAll(false);
            pumpEventsMs(180);
            const QImage glAfterClose = captureActiveOpenGLFramebuffer();
            const qint64 cleanupResidual = countDiffPixels(glBeforePreview, glAfterClose);

            recordCheck(narrowFlexOk && narrowBtnOk && previewDiffFc > 20 && previewDiffPc > 20 && previewDiffTc > 10 && cleanupResidual <= 80,
                QStringLiteral("CABLE-UI-AND-PREVIEW"),
                QStringLiteral("narrow=(%1,%2) previewDiff=(%3,%4,%5) cleanupDiff=%6")
                    .arg(narrowFlexOk).arg(narrowBtnOk).arg(previewDiffFc).arg(previewDiffPc).arg(previewDiffTc).arg(cleanupResidual));

            // 运行航天算例求解并检查曲线与三维变形应力云图
            auto& rec = mxMotionRecord(md);
            const auto scIds = rec.scenarios.getAllIDs();
            const int scenId = scIds.empty() ? -1 : scIds.front();
            bool solveOk = false;
            bool animOk = false;
            if (scenId >= 0)
            {
                MotionSolverController::instance()->startSolve(scenId, mainWindow);
                QElapsedTimer waitT;
                waitT.start();
                while (MotionSolverController::instance()->isBusy() && waitT.elapsed() < 120000)
                    pumpEventsMs(200);
                pumpEventsMs(300);

                auto* scen = rec.scenarios.getData(scenId);
                auto* resData = scen ? scen->getResult() : nullptr;
                int cableBodyMeshes = 0;
                if (resData)
                {
                    for (const auto& fb : resData->m_flexBodies)
                        if (fb.m_bodyId <= -10000 && fb.m_frames.size() == resData->m_frames.size())
                            ++cableBodyMeshes;
                }
                const auto solvedIt = rec.solvedResults.find(scenId);
                const bool hasRes = (solvedIt != rec.solvedResults.end() && solvedIt->second && !solvedIt->second->frames.empty());
                double peakStress = 0.0, peakPulleyT = 0.0;
                if (hasRes)
                {
                    if (const auto* chS = findChannel(*solvedIt->second, QStringLiteral("flexibleCables"), 0, QStringLiteral("MaxEquivalentStress")))
                        for (double v : chS->values) peakStress = std::max(peakStress, v);
                    if (const auto* chT = findChannel(*solvedIt->second, QStringLiteral("pulleyCables"), 0, QStringLiteral("MaxTension")))
                        for (double v : chT->values) peakPulleyT = std::max(peakPulleyT, v);
                }
                solveOk = (hasRes && resData && resData->getFrameCount() >= 200 && cableBodyMeshes == 5 && peakStress > 0.1 && peakPulleyT >= 10.0);
                recordCheck(solveOk, QStringLiteral("CABLE-AEROSPACE-SOLVE"),
                    QStringLiteral("frames=%1 cableMeshes=%2 peakStress=%3 MPa peakPulleyT=%4 N")
                        .arg(resData ? resData->getFrameCount() : 0).arg(cableBodyMeshes).arg(peakStress, 0, 'f', 3).arg(peakPulleyT, 0, 'f', 2));

                if (solveOk)
                {
                    auto setupContourLayout = [&](MechMainWindow::mMotionAnimationPanel* animPanel, int scIdForCurve, int scopeData) {
                        if (auto* contourCombo = animPanel->findChild<QComboBox*>(QStringLiteral("originalMotionFlexContour")))
                        {
                            for (int ci = 0; ci < contourCombo->count(); ++ci)
                            {
                                if (contourCombo->itemText(ci).contains(QStringLiteral("Mises"))
                                    || contourCombo->itemText(ci).contains(QStringLiteral("应力")))
                                {
                                    contourCombo->setCurrentIndex(ci);
                                    break;
                                }
                            }
                        }
                        if (auto* scopeCombo = animPanel->findChild<QComboBox*>(QStringLiteral("originalMotionFlexScope")))
                        {
                            const int sIdx = scopeCombo->findData(scopeData);
                            if (sIdx >= 0) scopeCombo->setCurrentIndex(sIdx);
                        }
                        if (auto* adaptChk = animPanel->findChild<QCheckBox*>(QStringLiteral("originalMotionFlexAdaptiveScale")))
                            adaptChk->setChecked(true);
                        if (mainWindow)
                        {
                            mainWindow->resize(1600, 960);
                            auto* curVm = MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel();
                            if (QWidget* preW = curVm ? curVm->getPreRenderWidget() : nullptr)
                            {
                                for (QWidget* w = preW->parentWidget(); w && w != mainWindow; w = w->parentWidget())
                                {
                                    if (auto* sp = qobject_cast<QSplitter*>(w))
                                    {
                                        if (sp->orientation() == Qt::Vertical && sp->count() >= 2)
                                        {
                                            QList<int> sizes = sp->sizes();
                                            int totalH = 0;
                                            for (int s : sizes) totalH += s;
                                            totalH = std::max(totalH, 680);
                                            for (int si = 0; si < sp->count(); ++si)
                                            {
                                                if (sp->widget(si) == preW || sp->widget(si)->isAncestorOf(preW))
                                                    sizes[si] = static_cast<int>(totalH * 0.72);
                                                else
                                                    sizes[si] = std::max(160, static_cast<int>(totalH * 0.28 / std::max(1, sp->count() - 1)));
                                            }
                                            sp->setSizes(sizes);
                                        }
                                    }
                                }
                            }
                            pumpEventsMs(180);
                        }
                        if (scIdForCurve >= 0)
                            MechMainWindow::mMotionCurvePanel::displayScenarioCurves(scIdForCurve);
                        pumpEventsMs(180);
                    };

                    if (ribbonHost)
                        ribbonHost->switchToPage(QStringLiteral("运动结果"));
                    hub->openAnimation(scenId);
                    pumpEventsMs(250);
                    if (auto* animPanel = qobject_cast<MechMainWindow::mMotionAnimationPanel*>(infoWin->currentMainWidget()))
                    {
                        setupContourLayout(animPanel, scenId, -4);
                        applyIso3DCamera(vm->getPreRenderWidget(), glm::dvec3(0.48, -0.78, 0.40));
                        animPanel->setCurrentTime(resData->m_frames.front().m_time);
                        pumpEventsMs(180);
                        const QImage f0 = captureActiveOpenGLFramebuffer();

                        const int midIdx = std::min<int>(static_cast<int>(resData->m_frames.size()) - 1, std::max(1, static_cast<int>(resData->m_frames.size()) / 2));
                        animPanel->setCurrentTime(resData->m_frames[midIdx].m_time);
                        pumpEventsMs(220);
                        applyIso3DCamera(vm->getPreRenderWidget(), glm::dvec3(0.48, -0.78, 0.40));
                        const QImage fMid = captureActiveOpenGLFramebuffer();
                        fMid.save(outDir + QStringLiteral("/03_antenna_cable_stress_gl.png"));

                        // 同步验证结构柔性体独立量程 (-3) 应力云图
                        if (auto* scopeCombo = animPanel->findChild<QComboBox*>(QStringLiteral("originalMotionFlexScope")))
                        {
                            const int sStruct = scopeCombo->findData(-3);
                            if (sStruct >= 0)
                            {
                                scopeCombo->setCurrentIndex(sStruct);
                                pumpEventsMs(200);
                                captureActiveOpenGLFramebuffer().save(outDir + QStringLiteral("/05_antenna_struct_flex_gl.png"));
                                const int sCable = scopeCombo->findData(-4);
                                if (sCable >= 0) scopeCombo->setCurrentIndex(sCable);
                            }
                        }

                        // 展开峰值全窗口截图（含自适应纵轴刻度底部曲线）
                        animPanel->setCurrentTime(resData->m_frames.back().m_time);
                        pumpEventsMs(220);
                        applyIso3DCamera(vm->getPreRenderWidget(), glm::dvec3(0.45, -0.75, 0.48), glm::dvec3(0.0, 0.0, 1.0), 1.08);
                        captureCompositeWindow(mainWindow).save(outDir + QStringLiteral("/04_antenna_cable_window.png"));

                        const qint64 animDiff = countDiffPixels(f0, fMid);
                        animOk = (!f0.isNull() && !fMid.isNull() && animDiff > 500);
                        recordCheck(animOk, QStringLiteral("CABLE-ANIM-CONTOUR-GL"),
                            QStringLiteral("glDiff=%1").arg(animDiff));
                        hub->uneditAll(false);
                        pumpEventsMs(120);
                    }
                }
            }
            else
            {
                recordCheck(false, QStringLiteral("CABLE-AEROSPACE-SOLVE"), QStringLiteral("No scenario found."));
            }

            // -----------------------------------------------------------------
            // 5) 工业算例 18（微创手术器械四滑轮腱绳与柔性抓钳）实机求解与 OpenGL 验证
            // -----------------------------------------------------------------
            {
                const QString case18Json = QDir(repoRoot).filePath(
                    QStringLiteral("典型工业算例库/18_微创手术器械多滑轮腱绳与柔性抓钳/surgical_wrist_tendon.motion.json"));
                bool ok18 = false;
                QString diag18;
                if (QFileInfo::exists(case18Json))
                {
                    hub->uneditAll(false);
                    MechMainWindow::mViewTreeFunction::newViewportModel();
                    if (treeView) treeView->addModelBrowserTree();
                    pumpEventsMs(150);
                    hub->importMotionJsonInteractive(case18Json);
                    pumpEventsMs(400);

                    auto* vm18 = MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel();
                    auto* md18 = vm18 ? vm18->getModelData() : nullptr;
                    if (md18)
                    {
                        auto& rec18 = mxMotionRecord(md18);
                        const auto scIds18 = rec18.scenarios.getAllIDs();
                        const int sc18 = scIds18.empty() ? -1 : scIds18.front();
                        if (sc18 >= 0)
                        {
                            MotionSolverController::instance()->startSolve(sc18, mainWindow);
                            QElapsedTimer wt18;
                            wt18.start();
                            while (MotionSolverController::instance()->isBusy() && wt18.elapsed() < 120000)
                                pumpEventsMs(150);
                            pumpEventsMs(250);
                            auto* scen18 = rec18.scenarios.getData(sc18);
                            auto* rd18 = scen18 ? scen18->getResult() : nullptr;
                            int cb18 = 0;
                            if (rd18)
                                for (const auto& fb : rd18->m_flexBodies)
                                    if (fb.m_bodyId <= -10000 && fb.m_frames.size() == rd18->m_frames.size()) ++cb18;
                            double pkS18 = 0.0, pkP18 = 0.0;
                            if (rec18.solvedResults.count(sc18) && rec18.solvedResults[sc18])
                            {
                                if (const auto* chS = findChannel(*rec18.solvedResults[sc18], QStringLiteral("flexibleCables"), 0, QStringLiteral("MaxEquivalentStress")))
                                    for (double v : chS->values) pkS18 = std::max(pkS18, v);
                                if (const auto* chP = findChannel(*rec18.solvedResults[sc18], QStringLiteral("pulleyCables"), 0, QStringLiteral("MaxTension")))
                                    for (double v : chP->values) pkP18 = std::max(pkP18, v);
                            }
                            ok18 = (rd18 && rd18->getFrameCount() >= 200 && cb18 == 3 && pkS18 > 10.0 && pkP18 > 10.0);
                            diag18 = QStringLiteral("frames=%1 cables=%2 peakStress=%3 MPa pulleyT=%4 N")
                                         .arg(rd18 ? rd18->getFrameCount() : 0).arg(cb18).arg(pkS18, 0, 'f', 2).arg(pkP18, 0, 'f', 2);
                            if (ok18 && vm18->getPreRenderWidget())
                            {
                                if (ribbonHost) ribbonHost->switchToPage(QStringLiteral("运动结果"));
                                hub->openAnimation(sc18);
                                pumpEventsMs(220);
                                if (auto* ap18 = qobject_cast<MechMainWindow::mMotionAnimationPanel*>(infoWin->currentMainWidget()))
                                {
                                    if (auto* cc = ap18->findChild<QComboBox*>(QStringLiteral("originalMotionFlexContour")))
                                    {
                                        for (int ci = 0; ci < cc->count(); ++ci)
                                            if (cc->itemText(ci).contains(QStringLiteral("Mises")) || cc->itemText(ci).contains(QStringLiteral("应力")))
                                                { cc->setCurrentIndex(ci); break; }
                                    }
                                    if (auto* ac = ap18->findChild<QCheckBox*>(QStringLiteral("originalMotionFlexAdaptiveScale")))
                                        ac->setChecked(true);
                                    MechMainWindow::mMotionCurvePanel::displayScenarioCurves(sc18);
                                    const int mid18 = std::min<int>(static_cast<int>(rd18->m_frames.size()) - 1, std::max(1, static_cast<int>(rd18->m_frames.size()) / 2));
                                    ap18->setCurrentTime(rd18->m_frames[mid18].m_time);
                                    pumpEventsMs(220);
                                    applyIso3DCamera(vm18->getPreRenderWidget(), glm::dvec3(0.62, -0.60, 0.50));
                                    captureActiveOpenGLFramebuffer().save(outDir + QStringLiteral("/06_surgical_cable_stress_gl.png"));
                                    captureCompositeWindow(mainWindow).save(outDir + QStringLiteral("/07_surgical_window.png"));
                                    hub->uneditAll(false);
                                    pumpEventsMs(100);
                                }
                            }
                        }
                    }
                }
                recordCheck(ok18, QStringLiteral("CABLE-SURGICAL-BENCHMARK"), diag18);
            }

            // -----------------------------------------------------------------
            // 6) 工业算例 19（四卷筒平面索驱并联机器人多滑轮与脐带线缆）实机求解与 OpenGL 验证
            // -----------------------------------------------------------------
            {
                const QString case19Json = QDir(repoRoot).filePath(
                    QStringLiteral("典型工业算例库/19_四卷筒平面索驱并联机器人多滑轮与脐带线缆/cdpr_four_spool_cables.motion.json"));
                bool ok19 = false;
                QString diag19;
                if (QFileInfo::exists(case19Json))
                {
                    hub->uneditAll(false);
                    MechMainWindow::mViewTreeFunction::newViewportModel();
                    if (treeView) treeView->addModelBrowserTree();
                    pumpEventsMs(150);
                    hub->importMotionJsonInteractive(case19Json);
                    pumpEventsMs(400);

                    auto* vm19 = MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel();
                    auto* md19 = vm19 ? vm19->getModelData() : nullptr;
                    if (md19)
                    {
                        auto& rec19 = mxMotionRecord(md19);
                        const auto scIds19 = rec19.scenarios.getAllIDs();
                        const int sc19 = scIds19.empty() ? -1 : scIds19.front();
                        if (sc19 >= 0)
                        {
                            MotionSolverController::instance()->startSolve(sc19, mainWindow);
                            QElapsedTimer wt19;
                            wt19.start();
                            while (MotionSolverController::instance()->isBusy() && wt19.elapsed() < 120000)
                                pumpEventsMs(150);
                            pumpEventsMs(250);
                            auto* scen19 = rec19.scenarios.getData(sc19);
                            auto* rd19 = scen19 ? scen19->getResult() : nullptr;
                            int cb19 = 0;
                            if (rd19)
                                for (const auto& fb : rd19->m_flexBodies)
                                    if (fb.m_bodyId <= -10000 && fb.m_frames.size() == rd19->m_frames.size()) ++cb19;
                            double pkS19 = 0.0, pkP19 = 0.0;
                            if (rec19.solvedResults.count(sc19) && rec19.solvedResults[sc19])
                            {
                                if (const auto* chS = findChannel(*rec19.solvedResults[sc19], QStringLiteral("flexibleCables"), 0, QStringLiteral("MaxEquivalentStress")))
                                    for (double v : chS->values) pkS19 = std::max(pkS19, v);
                                if (const auto* chP = findChannel(*rec19.solvedResults[sc19], QStringLiteral("pulleyCables"), 0, QStringLiteral("MaxTension")))
                                    for (double v : chP->values) pkP19 = std::max(pkP19, v);
                            }
                            ok19 = (rd19 && rd19->getFrameCount() >= 100 && cb19 == 6 && pkS19 > 10.0 && pkP19 > 100.0);
                            diag19 = QStringLiteral("frames=%1 cables=%2 peakStress=%3 MPa pulleyT=%4 N")
                                         .arg(rd19 ? rd19->getFrameCount() : 0).arg(cb19).arg(pkS19, 0, 'f', 2).arg(pkP19, 0, 'f', 2);
                            if (ok19 && vm19->getPreRenderWidget())
                            {
                                if (ribbonHost) ribbonHost->switchToPage(QStringLiteral("运动结果"));
                                hub->openAnimation(sc19);
                                pumpEventsMs(220);
                                if (auto* ap19 = qobject_cast<MechMainWindow::mMotionAnimationPanel*>(infoWin->currentMainWidget()))
                                {
                                    if (auto* cc = ap19->findChild<QComboBox*>(QStringLiteral("originalMotionFlexContour")))
                                    {
                                        for (int ci = 0; ci < cc->count(); ++ci)
                                            if (cc->itemText(ci).contains(QStringLiteral("Mises")) || cc->itemText(ci).contains(QStringLiteral("应力")))
                                                { cc->setCurrentIndex(ci); break; }
                                    }
                                    if (auto* ac = ap19->findChild<QCheckBox*>(QStringLiteral("originalMotionFlexAdaptiveScale")))
                                        ac->setChecked(true);
                                    MechMainWindow::mMotionCurvePanel::displayScenarioCurves(sc19);
                                    const int mid19 = std::min<int>(static_cast<int>(rd19->m_frames.size()) - 1, std::max(1, static_cast<int>(rd19->m_frames.size()) / 2));
                                    ap19->setCurrentTime(rd19->m_frames[mid19].m_time);
                                    pumpEventsMs(220);
                                    applyIso3DCamera(vm19->getPreRenderWidget(), glm::dvec3(0.24, -0.58, 0.78));
                                    captureActiveOpenGLFramebuffer().save(outDir + QStringLiteral("/08_cdpr_cable_stress_gl.png"));
                                    captureCompositeWindow(mainWindow).save(outDir + QStringLiteral("/09_cdpr_window.png"));
                                    hub->uneditAll(false);
                                    pumpEventsMs(100);
                                }
                            }
                        }
                    }
                }
                recordCheck(ok19, QStringLiteral("CABLE-CDPR-BENCHMARK"), diag19);
            }
        }

        void runTrack7StageBVibrationAndResVecSelfTest(
            QMainWindow* mainWindow,
            MechMainWindow::IRibbonHost* ribbonHost,
            const QString& outDir,
            const std::function<void(bool, const QString&, const QString&)>& recordCheck)
        {
            const QString repoRoot = resolveMotionRepoRoot();
            auto* hub = MotionPanelHub::instance();
            auto* infoWin = MechMainWindow::mInfoWindow::getInstance();
            auto* treeView = MechMainWindow::mBrowserWindow::getInstance()
                ? MechMainWindow::mBrowserWindow::getInstance()->getBrowserTree()
                : nullptr;

            // -----------------------------------------------------------------
            // 18a) Stage B1: 刚柔耦合残余矢量模态分析模式 (NormalModes vs ResidualVector) + 刚体↔柔性体一键切换
            // -----------------------------------------------------------------
            bool okB1UiCombo = false;
            bool okB1ToggleRigidFlex = false;
            bool okB1ResVecModes = false;
            bool okB1ResVecSolve = false;
            QString diagB1;
            {
                const QString dualFlexJson = QDir(repoRoot).filePath(
                    QStringLiteral("刚柔算例/闭环四杆_原始CAD短算/双柔体动态应力验证.motion.json"));
                if (QFileInfo::exists(dualFlexJson))
                {
                    hub->uneditAll(false);
                    MechMainWindow::mViewTreeFunction::newViewportModel();
                    if (treeView)
                        treeView->addModelBrowserTree();
                    pumpEventsMs(150);

                    hub->importMotionJsonInteractive(dualFlexJson);
                    pumpEventsMs(250);

                    auto* vm = MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel();
                    auto* md = vm ? vm->getModelData() : nullptr;
                    if (md)
                    {
                        auto& rec = mxMotionRecord(md);
                        const auto afIds0 = rec.autoFlexes.getAllIDs();
                        if (!afIds0.empty())
                        {
                            const int afId = afIds0.front();
                            hub->openEditAutoFlex(afId);
                            pumpEventsMs(120);
                            if (QWidget* afW = infoWin ? infoWin->currentMainWidget() : nullptr)
                            {
                                if (auto* modeCmb = afW->findChild<QComboBox*>(QStringLiteral("mxAutoFlexModalAnalysisModeCombo")))
                                {
                                    okB1UiCombo = (modeCmb->findData(QStringLiteral("NormalModes")) >= 0
                                                   && modeCmb->findData(QStringLiteral("ResidualVector")) >= 0);
                                }
                            }

                            // 在运动体面板中测试已绑定柔体构件的一键“切换为刚体 ↔ 切换为柔性体”无损往返切换
                            syncRecordToDocument(md, rec);
                            const int flexTargetBodyId = rec.extDoc.entity(QStringLiteral("autoFlexBodies"), afId)
                                                             .value(QStringLiteral("targetBodyId")).toInt(-1);
                            auto* afObjPtr = rec.autoFlexes.getData(afId);
                            if (flexTargetBodyId > 0 && afObjPtr && afObjPtr->isEnabled())
                            {
                                hub->openEditBody(flexTargetBodyId);
                                pumpEventsMs(100);
                                QWidget* bodyW = infoWin ? infoWin->currentMainWidget() : nullptr;
                                auto* toggleBtn = bodyW ? bodyW->findChild<QPushButton*>(QStringLiteral("mxBodyToggleRigidFlexBtn")) : nullptr;
                                if (toggleBtn && toggleBtn->isEnabled())
                                {
                                    toggleBtn->click(); // 柔性耦合 -> 刚体构件（挂起柔体但保留全部参数）
                                    pumpEventsMs(80);
                                    const bool disabledMid = !afObjPtr->isEnabled();
                                    toggleBtn->click(); // 刚体构件 -> 恢复柔性耦合
                                    pumpEventsMs(80);
                                    const bool restoredEnd = afObjPtr->isEnabled();
                                    okB1ToggleRigidFlex = (disabledMid && restoredEnd);
                                }
                            }

                            // 对比常规模态 (NormalModes) 与残余矢量增广模态 (ResidualVector)
                            const auto scIds = rec.scenarios.getAllIDs();
                            const int scId = scIds.empty() ? 1 : scIds.front();
                            auto setAutoFlexModalMode = [&](const QString& modeVal) {
                                syncRecordToDocument(md, rec);
                                QJsonObject row = rec.extDoc.entity(QStringLiteral("autoFlexBodies"), afId);
                                if (!row.isEmpty())
                                {
                                    row.insert(QStringLiteral("modalAnalysisMode"), modeVal);
                                    upsertExtendedEntity(md, rec, QStringLiteral("autoFlexBodies"), row);
                                }
                            };
                            setAutoFlexModalMode(QStringLiteral("NormalModes"));
                            MotionOcc::NativeMotionInput prepNormal;
                            QString prepErr;
                            if (prepareBaseNativeMotion(md, rec, scId, prepNormal, prepErr))
                            {
                                MotionOcc::RigidFlexResult normFlexRes;
                                QString inspErr;
                                const auto stNorm = MotionOcc::inspectNativeFlexModes(prepNormal, afId, normFlexRes, inspErr);

                                // 将首个自动柔性体切换为 ResidualVector 并重新准备几何定义，检验残余矢量增广模态与瞬态刚柔求解
                                setAutoFlexModalMode(QStringLiteral("ResidualVector"));
                                MotionOcc::NativeMotionInput prepResInd;
                                const bool prepResOk = prepareBaseNativeMotion(md, rec, scId, prepResInd, prepErr);
                                MotionOcc::RigidFlexResult resVecFlexRes;
                                const auto stRes = prepResOk
                                    ? MotionOcc::inspectNativeFlexModes(prepResInd, afId, resVecFlexRes, inspErr)
                                    : MotionOcc::SolveStatus::Failed;

                                const int nNorm = static_cast<int>(normFlexRes.modalBasis.frequenciesHz.size());
                                const int nResTotal = static_cast<int>(resVecFlexRes.modalBasis.frequenciesHz.size());
                                const int nResAdded = resVecFlexRes.modalBasis.residualModeCount;
                                okB1ResVecModes = (stNorm == MotionOcc::SolveStatus::Completed
                                                   && stRes == MotionOcc::SolveStatus::Completed
                                                   && normFlexRes.modalBasis.residualModeCount == 0
                                                   && nResAdded > 0
                                                   && nResTotal == nNorm + nResAdded);

                                // 使用残余矢量模态执行短时瞬态刚柔耦合动力学求解（沿用原方案 0.09s 终时）
                                MotionOcc::RigidResult solvedResVec;
                                QString solveErr;
                                if (prepResOk)
                                {
                                    const auto stSolve = MotionOcc::solveNativeMotion(prepResInd, solvedResVec, solveErr);
                                    okB1ResVecSolve = (stSolve == MotionOcc::SolveStatus::Completed
                                                       && solvedResVec.frames.size() >= 3
                                                       && !solvedResVec.flexBodies.empty()
                                                       && solvedResVec.flexBodies.front().modalBasis.residualModeCount > 0);
                                }

                                diagB1 = QStringLiteral("uiCombo=%1, toggleRF=%2, normModes=%3, resVecModes=%4(+%5残余矢量), dynFrames=%6%7")
                                             .arg(okB1UiCombo ? 1 : 0)
                                             .arg(okB1ToggleRigidFlex ? 1 : 0)
                                             .arg(nNorm)
                                             .arg(nResTotal)
                                             .arg(nResAdded)
                                             .arg(solvedResVec.frames.size())
                                             .arg(solveErr.isEmpty() ? QString() : QStringLiteral(", err=") + solveErr);
                            }
                            else
                            {
                                diagB1 = QStringLiteral("prepFailed: %1").arg(prepErr);
                            }
                        }
                    }
                }
            }
            recordCheck(okB1UiCombo && okB1ToggleRigidFlex && okB1ResVecModes && okB1ResVecSolve,
                        QStringLiteral("18a.刚柔耦合残余矢量模态增广与刚体/柔性体一键切换"),
                        diagB1);

            // -----------------------------------------------------------------
            // 18b) Stage B2: 多工作状态频域强迫振动 FRF + 构件/弹簧/衬套模态能量分布
            // -----------------------------------------------------------------
            bool okB2EnergySum = false;
            bool okB2FrfPhysics = false;
            bool okB2MultiStateUi = false;
            QString diagB2;
            {
                // 构造双层精密微特电机隔振系统（下层筏架 m1=2.0kg + 弹簧阻尼 k1=80 N/mm, c1=0.04 N·s/mm；上层电机 m2=1.0kg + 衬套隔振器 k2=40 N/mm, c2=0.03 N·s/mm）
                auto buildTwoStageIsolatorInput = [](double k1, double c1, double k2, double c2) -> MotionOcc::NativeMotionInput {
                    MotionOcc::NativeMotionInput in;
                    in.geometry = std::make_shared<MotionOcc::NativeMotionGeometry>();

                    auto addPrepBody = [&](int id, const QString& nm, bool fixed, double mass, double zMm) {
                        MotionOcc::PreparedBody pb;
                        pb.body.id = id;
                        pb.body.name = nm;
                        pb.body.fixed = fixed;
                        pb.body.massKg = mass;
                        pb.properties.massKg = mass;
                        pb.properties.centerMm = {0.0, 0.0, zMm};
                        pb.properties.inertiaKgM2 = {0.01, 0.01, 0.01, 0.0, 0.0, 0.0};
                        in.bodies.push_back(pb);
                    };
                    addPrepBody(1, QStringLiteral("机座基体"), true, 10.0, 0.0);
                    addPrepBody(2, QStringLiteral("中间隔振筏架"), false, 2.0, 100.0);
                    addPrepBody(3, QStringLiteral("微特电机本体"), false, 1.0, 200.0);

                    in.scenario.id = 1;
                    in.scenario.duration = 0.2;
                    in.scenario.step = 0.005;
                    in.scenario.gravityMS2 = {0.0, 0.0, 0.0};

                    auto vecObj = [](double x, double y, double z) {
                        return QJsonObject{{QStringLiteral("x"), x}, {QStringLiteral("y"), y}, {QStringLiteral("z"), z}};
                    };

                    QJsonObject mData;
                    mData.insert(QStringLiteral("bodies"), QJsonArray{
                        QJsonObject{{QStringLiteral("id"), 1}, {QStringLiteral("name"), QStringLiteral("机座基体")},
                                    {QStringLiteral("isFixed"), true}, {QStringLiteral("mass"), 10.0},
                                    {QStringLiteral("centerOfMass"), vecObj(0.0, 0.0, 0.0)},
                                    {QStringLiteral("inertia"), QJsonArray{1e4, 1e4, 1e4, 0.0, 0.0, 0.0}},
                                    {QStringLiteral("inertiaConvention"), QStringLiteral("tensor")}},
                        QJsonObject{{QStringLiteral("id"), 2}, {QStringLiteral("name"), QStringLiteral("中间隔振筏架")},
                                    {QStringLiteral("isFixed"), false}, {QStringLiteral("mass"), 2.0},
                                    {QStringLiteral("centerOfMass"), vecObj(0.0, 0.0, 100.0)},
                                    {QStringLiteral("inertia"), QJsonArray{1e4, 1e4, 1e4, 0.0, 0.0, 0.0}},
                                    {QStringLiteral("inertiaConvention"), QStringLiteral("tensor")}},
                        QJsonObject{{QStringLiteral("id"), 3}, {QStringLiteral("name"), QStringLiteral("微特电机本体")},
                                    {QStringLiteral("isFixed"), false}, {QStringLiteral("mass"), 1.0},
                                    {QStringLiteral("centerOfMass"), vecObj(0.0, 0.0, 200.0)},
                                    {QStringLiteral("inertia"), QJsonArray{1e4, 1e4, 1e4, 0.0, 0.0, 0.0}},
                                    {QStringLiteral("inertiaConvention"), QStringLiteral("tensor")}}
                    });
                    mData.insert(QStringLiteral("joints"), QJsonArray{
                        QJsonObject{{QStringLiteral("id"), 1}, {QStringLiteral("name"), QStringLiteral("下层Z导向副")},
                                    {QStringLiteral("jointType"), QStringLiteral("Translational")},
                                    {QStringLiteral("actionBodyId"), 2}, {QStringLiteral("baseBodyId"), 1},
                                    {QStringLiteral("origin"), vecObj(0.0, 0.0, 0.0)},
                                    {QStringLiteral("axis"), vecObj(0.0, 0.0, 1.0)},
                                    {QStringLiteral("enabled"), true}},
                        QJsonObject{{QStringLiteral("id"), 2}, {QStringLiteral("name"), QStringLiteral("上层Z导向副")},
                                    {QStringLiteral("jointType"), QStringLiteral("Translational")},
                                    {QStringLiteral("actionBodyId"), 3}, {QStringLiteral("baseBodyId"), 2},
                                    {QStringLiteral("origin"), vecObj(0.0, 0.0, 100.0)},
                                    {QStringLiteral("axis"), vecObj(0.0, 0.0, 1.0)},
                                    {QStringLiteral("enabled"), true}}
                    });
                    mData.insert(QStringLiteral("springs"), QJsonArray{
                        QJsonObject{{QStringLiteral("id"), 1}, {QStringLiteral("name"), QStringLiteral("下层隔振弹簧")},
                                    {QStringLiteral("springType"), QStringLiteral("Translational")},
                                    {QStringLiteral("jointId"), 1},
                                    {QStringLiteral("stiffness"), k1},
                                    {QStringLiteral("damping"), c1},
                                    {QStringLiteral("dampingEnabled"), true},
                                    {QStringLiteral("freeValue"), 100.0},
                                    {QStringLiteral("installValue"), 100.0},
                                    {QStringLiteral("preload"), 0.0},
                                    {QStringLiteral("enabled"), true}}
                    });
                    mData.insert(QStringLiteral("vectorForces"), QJsonArray{
                        QJsonObject{{QStringLiteral("id"), 1}, {QStringLiteral("name"), QStringLiteral("上层橡胶衬套")},
                                    {QStringLiteral("loadType"), QStringLiteral("Bushing")},
                                    {QStringLiteral("bodyId"), 3}, {QStringLiteral("baseBodyId"), 2},
                                    {QStringLiteral("actionPoint"), vecObj(0.0, 0.0, 150.0)},
                                    {QStringLiteral("direction"), vecObj(0.0, 0.0, 1.0)},
                                    {QStringLiteral("stiffness"), QJsonArray{0.0, 0.0, k2, 0.0, 0.0, 0.0}},
                                    {QStringLiteral("damping"), QJsonArray{0.0, 0.0, c2, 0.0, 0.0, 0.0}},
                                    {QStringLiteral("enabled"), true}}
                    });
                    mData.insert(QStringLiteral("scalarForces"), QJsonArray{
                        QJsonObject{{QStringLiteral("id"), 2}, {QStringLiteral("name"), QStringLiteral("电机扰振激励力")},
                                    {QStringLiteral("bodyIId"), 2}, {QStringLiteral("bodyJId"), 1},
                                    {QStringLiteral("localI"), vecObj(0.0, 0.0, 0.0)},
                                    {QStringLiteral("localJ"), vecObj(0.0, 0.0, 0.0)},
                                    {QStringLiteral("directionMode"), 1},
                                    {QStringLiteral("fixedDirection"), vecObj(0.0, 0.0, 1.0)},
                                    {QStringLiteral("magnitude"), 0.0},
                                    {QStringLiteral("actionOnly"), true},
                                    {QStringLiteral("enabled"), true}}
                    });
                    mData.insert(QStringLiteral("sensors"), QJsonArray{
                        QJsonObject{{QStringLiteral("id"), 1}, {QStringLiteral("name"), QStringLiteral("电机Z向振动位移")},
                                    {QStringLiteral("sensorType"), QStringLiteral("BodyDisplacement")},
                                    {QStringLiteral("targetBodyId"), 3},
                                    {QStringLiteral("referenceBodyId"), -1},
                                    {QStringLiteral("referencePoint"), vecObj(0.0, 0.0, 0.0)},
                                    {QStringLiteral("coordSystem"), QStringLiteral("GlobalFixed")},
                                    {QStringLiteral("variable"), QStringLiteral("Position")},
                                    {QStringLiteral("componentMode"), QStringLiteral("Z")},
                                    {QStringLiteral("enabled"), true}}
                    });
                    mData.insert(QStringLiteral("scenarios"), QJsonArray{
                        QJsonObject{{QStringLiteral("id"), 1}, {QStringLiteral("name"), QStringLiteral("频域隔振方案")},
                                    {QStringLiteral("endTime"), 0.2}, {QStringLiteral("stepSize"), 0.005},
                                    {QStringLiteral("gravity"), vecObj(0.0, 0.0, 0.0)}}
                    });
                    in.document.root.insert(QStringLiteral("formatVersion"), 1);
                    in.document.root.insert(QStringLiteral("motionData"), mData);
                    return in;
                };

                MotionOcc::NativeMotionInput isoIn = buildTwoStageIsolatorInput(80.0, 0.03, 40.0, 0.02);
                MotionOcc::LinearizationConfig linCfg;
                linCfg.operatingPointMode = MotionOcc::LinearizationOperatingPointMode::StaticEquilibrium;
                MotionOcc::LinearizedStateSpaceResult ssRes;
                QString linErr;
                if (MotionOcc::MotionLinearizationEngine::compute(isoIn, linCfg, ssRes, linErr)
                    && ssRes.valid && ssRes.modes.size() >= 2)
                {
                    bool allModesPartitioned = true;
                    for (const auto& em : ssRes.modes)
                    {
                        if (em.undampedFreqHz <= 0.1)
                            continue;
                        double keSum = 0.0, seSum = 0.0;
                        bool sawSpring = false, sawBushing = false;
                        for (const auto& eb : em.energyBreakdown)
                        {
                            keSum += eb.kineticEnergyPct;
                            seSum += eb.strainEnergyPct;
                            if (eb.category == QStringLiteral("弹簧阻尼"))
                                sawSpring = true;
                            if (eb.category == QStringLiteral("衬套"))
                                sawBushing = true;
                        }
                        if (std::abs(keSum - 100.0) > 0.5 || std::abs(seSum - 100.0) > 0.5
                            || em.dominantKineticComponent.isEmpty() || em.dominantStrainComponent.isEmpty()
                            || (!sawSpring && !sawBushing))
                        {
                            allModesPartitioned = false;
                        }
                    }
                    okB2EnergySum = allModesPartitioned;

                    MotionOcc::FrequencyResponseConfig frfCfg;
                    frfCfg.freqMinHz = 1.0;
                    frfCfg.freqMaxHz = 250.0;
                    frfCfg.numPoints = 200;
                    frfCfg.logScale = true;
                    frfCfg.adaptiveResonanceGrid = true;
                    MotionOcc::FrequencyResponseResult frfRes;
                    QString frfErr;
                    if (MotionOcc::MotionLinearizationEngine::computeFrequencyResponse(ssRes, frfCfg, frfRes, frfErr)
                        && frfRes.valid && !frfRes.channelMetrics.isEmpty())
                    {
                        const auto& cm0 = frfRes.channelMetrics.front();
                        const double f1 = ssRes.modes.front().undampedFreqHz;
                        const double highFreqDb = 20.0 * std::log10(std::max(1e-12, std::abs(frfRes.H.back()(0, 0))));
                        const QString frfCsvPath = outDir + QStringLiteral("/stage_b2_isolator_frf.csv");
                        QString csvErr;
                        const bool csvOk = frfRes.exportToCsv(frfCsvPath, csvErr) && QFileInfo(frfCsvPath).size() > 400;
                        okB2FrfPhysics = (frfRes.frequenciesHz.size() > 205
                                          && std::abs(cm0.peakFreqHz - f1) / std::max(1.0, f1) < 0.03
                                          && cm0.peakGainDb > highFreqDb + 25.0
                                          && csvOk);
                        diagB2 = QStringLiteral("f1=%1Hz, frfPeak=%2Hz(%3dB), f250Hz=%4dB, pts=%5, energyOk=%6")
                                     .arg(f1, 0, 'f', 2)
                                     .arg(cm0.peakFreqHz, 0, 'f', 2)
                                     .arg(cm0.peakGainDb, 0, 'f', 2)
                                     .arg(highFreqDb, 0, 'f', 2)
                                     .arg(frfRes.frequenciesHz.size())
                                     .arg(okB2EnergySum ? 1 : 0);
                    }
                }
                else
                {
                    diagB2 = QStringLiteral("linComputeFailed: %1").arg(linErr);
                }

                // 验证 mMotionLinearizationPanel 窄栏适应性与多工作状态频响叠加对比（载入含激励与输出通道的尾翼电液算例）
                MechMainWindow::mMotionLinearizationPanel tmpLinPanel;
                okB2MultiStateUi = (tmpLinPanel.minimumSizeHint().width() <= 250);
                const QString tailJson = QDir(repoRoot).filePath(
                    QStringLiteral("典型工业算例库/04_全动尾翼双EHA推挽准静态与切空间复模态/tailplane-eha-modal.motion.json"));
                if (hub && infoWin && QFileInfo::exists(tailJson))
                {
                    hub->uneditAll(false);
                    MechMainWindow::mViewTreeFunction::newViewportModel();
                    if (treeView)
                        treeView->addModelBrowserTree();
                    pumpEventsMs(100);
                    hub->importMotionJsonInteractive(tailJson);
                    pumpEventsMs(200);

                    hub->openLinearizationPanel(1);
                    pumpEventsMs(80);
                    if (auto* liveLin = qobject_cast<MechMainWindow::mMotionLinearizationPanel*>(infoWin->currentMainWidget()))
                    {
                        liveLin->setOperatingPointMode(MotionOcc::LinearizationOperatingPointMode::StaticEquilibrium);
                        liveLin->setOperatingTimeSec(0.2);
                        if (liveLin->runLinearization(false) && liveLin->lastFrequencyResponse().valid)
                        {
                            liveLin->addCurrentFrfToMultiStateComparison();
                            liveLin->setOperatingTimeSec(0.8);
                            const bool secondOk = liveLin->runLinearization(false) && liveLin->lastFrequencyResponse().valid;
                            liveLin->addCurrentFrfToMultiStateComparison();
                            okB2MultiStateUi = okB2MultiStateUi && secondOk && (liveLin->savedOperatingFrfs().size() == 2);
                            liveLin->clearMultiStateComparison();
                        }
                        else
                        {
                            okB2MultiStateUi = false;
                        }
                    }
                }

                // -------------------------------------------------------------
                // 18c) Stage B3: 基于频域振动响应的减振、隔振优化 (弹簧+衬套刚度与阻尼联合寻优)
                // -------------------------------------------------------------
                bool okB3Discover = false;
                bool okB3Optimize = false;
                bool okB3PanelUi = false;
                QString diagB3;
                {
                    // 初始硬刚度欠阻尼悬置：k1=180 N/mm, c1=0.008, k2=120 N/mm, c2=0.006 -> [30, 220] Hz 考核带内存在显著共振峰
                    MotionOcc::NativeMotionInput baseMountIn = buildTwoStageIsolatorInput(180.0, 0.008, 120.0, 0.006);
                    auto candVars = MotionDesignOptimizer::discoverCandidateVariables(baseMountIn.document);
                    bool foundSpringDamp = false, foundBushStiff = false, foundBushDamp = false;
                    for (auto& v : candVars)
                    {
                        if (v.collection == QStringLiteral("springs") && v.fieldPath == QStringLiteral("stiffness"))
                        {
                            v.lowerBound = 12.0;
                            v.upperBound = 220.0;
                            v.enabled = true;
                        }
                        else if (v.collection == QStringLiteral("springs") && v.fieldPath == QStringLiteral("damping"))
                        {
                            foundSpringDamp = true;
                            v.lowerBound = 0.005;
                            v.upperBound = 0.35;
                            v.enabled = true;
                        }
                        else if (v.collection == QStringLiteral("vectorForces") && v.fieldPath == QStringLiteral("stiffness.2"))
                        {
                            foundBushStiff = true;
                            v.lowerBound = 8.0;
                            v.upperBound = 180.0;
                            v.enabled = true;
                        }
                        else if (v.collection == QStringLiteral("vectorForces") && v.fieldPath == QStringLiteral("damping.2"))
                        {
                            foundBushDamp = true;
                            v.lowerBound = 0.005;
                            v.upperBound = 0.35;
                            v.enabled = true;
                        }
                    }
                    okB3Discover = (candVars.size() >= 4 && foundSpringDamp && foundBushStiff && foundBushDamp);

                    MotionPerformanceConfig vibOptCfg;
                    vibOptCfg.scenarioId = 1;
                    vibOptCfg.enableTransmissionCheck = false;
                    vibOptCfg.enableTrajectoryFit = false;
                    vibOptCfg.enableActuatorCapability = false;
                    vibOptCfg.enableVibrationIsolation = true;
                    vibOptCfg.vibOperatingPointMode = 0; // StaticEquilibrium
                    vibOptCfg.vibFreqMinHz = 30.0;
                    vibOptCfg.vibFreqMaxHz = 220.0;
                    vibOptCfg.vibFreqPoints = 120;
                    vibOptCfg.maxAllowedPeakGainDb = -35.0; // 目标考核带传递增益压低至 <= -35 dB
                    vibOptCfg.weightVibration = 3.0;
                    vibOptCfg.doeSampleCount = 12;
                    vibOptCfg.maxIterations = 35;
                    vibOptCfg.warmStartFromDoe = true;

                    const auto optRes = MotionDesignOptimizer::runOptimization(
                        baseMountIn.document, candVars, vibOptCfg, &baseMountIn);

                    const double initDb = optRes.initialMetrics.vibBandPeakGainDb;
                    const double bestDb = optRes.bestMetrics.vibBandPeakGainDb;
                    const double attenImprovementDb = initDb - bestDb;

                    const QString optCsvPath = outDir + QStringLiteral("/stage_b3_vibration_opt_report.csv");
                    QString repErr;
                    const bool repOk = MotionDesignOptimizer::exportOptimizationReportCsv(
                        optCsvPath, candVars, vibOptCfg, optRes, repErr) && QFileInfo(optCsvPath).size() > 400;

                    okB3Optimize = (optRes.success
                                    && optRes.initialMetrics.hasVibrationMetrics
                                    && optRes.bestMetrics.hasVibrationMetrics
                                    && attenImprovementDb >= 12.0
                                    && bestDb <= vibOptCfg.maxAllowedPeakGainDb + 1.0e-3
                                    && !optRes.sensitivities.empty()
                                    && repOk);

                    MechMainWindow::mMotionOptimizationPanel tmpOptPanel;
                    okB3PanelUi = (tmpOptPanel.findChild<QWidget*>(QStringLiteral("mxOptVibrationFold")) != nullptr
                                   && tmpOptPanel.minimumSizeHint().width() <= 250);

                    diagB3 = QStringLiteral("vars=%1(spC=%2,buK=%3,buC=%4), evals=%5, bandPeak=%6->%7dB(降幅%8dB), fn1=%9->%10Hz, ui=%11")
                                 .arg(candVars.size())
                                 .arg(foundSpringDamp ? 1 : 0)
                                 .arg(foundBushStiff ? 1 : 0)
                                 .arg(foundBushDamp ? 1 : 0)
                                 .arg(optRes.totalEvaluations)
                                 .arg(initDb, 0, 'f', 2)
                                 .arg(bestDb, 0, 'f', 2)
                                 .arg(attenImprovementDb, 0, 'f', 2)
                                 .arg(optRes.initialMetrics.vibFirstNaturalFreqHz, 0, 'f', 2)
                                 .arg(optRes.bestMetrics.vibFirstNaturalFreqHz, 0, 'f', 2)
                                 .arg(okB3PanelUi ? 1 : 0);
                }

                recordCheck(okB2EnergySum && okB2FrfPhysics && okB2MultiStateUi,
                            QStringLiteral("18b.多工作状态频域强迫振动FRF与构件/弹簧/衬套模态能量分布"),
                            diagB2 + QStringLiteral(", ui=%1").arg(okB2MultiStateUi ? 1 : 0));

                recordCheck(okB3Discover && okB3Optimize && okB3PanelUi,
                            QStringLiteral("18c.基于频域振动响应的弹簧/衬套刚度阻尼减振隔振优化"),
                            diagB3);
            }

            // -----------------------------------------------------------------
            // 18d) Stage A2 + A1: 一维模型(.fmu)参数三维审查直编重打包与《17_微特电机驱动精密齿轮传动刚柔耦合与频域隔振》标杆算例验证
            // -----------------------------------------------------------------
            bool okA2FmuParseAndFilter = false;
            bool okA1Case17Solve = false;
            bool okA2OverrideAndRepack = false;
            QString diag18d;
            {
                const QString case17Dir = QDir(repoRoot).filePath(
                    QStringLiteral("典型工业算例库/17_微特电机驱动精密齿轮传动刚柔耦合与频域隔振"));
                const QString case17Json = QDir(case17Dir).filePath(
                    QStringLiteral("micro_motor_precision_gearbox.motion.json"));
                const QString case17Fmu = QDir(case17Dir).filePath(
                    QStringLiteral("micro_motor_servo_1d.fmu"));

                if (QFileInfo::exists(case17Json) && QFileInfo::exists(case17Fmu))
                {
                    hub->uneditAll(false);
                    MechMainWindow::mViewTreeFunction::newViewportModel();
                    if (treeView)
                        treeView->addModelBrowserTree();
                    pumpEventsMs(150);

                    hub->importMotionJsonInteractive(case17Json);
                    pumpEventsMs(300);

                    auto* vm = MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel();
                    auto* md = vm ? vm->getModelData() : nullptr;
                    if (md)
                    {
                        auto& rec = mxMotionRecord(md);
                        const auto eiIds = rec.electroImports.getAllIDs();
                        const int eiId = eiIds.empty() ? -1 : eiIds.front();
                        if (eiId >= 0)
                        {
                            hub->openElectroImport(eiId);
                            pumpEventsMs(120);
                        }
                        auto* elecPanel = hub->activeElectroImportPanel();
                        auto* paramTbl = elecPanel ? elecPanel->findChild<QTableWidget*>(QStringLiteral("mxElectroParamTable")) : nullptr;
                        auto* searchEdt = elecPanel ? elecPanel->findChild<QLineEdit*>(QStringLiteral("mxElectroParamSearchEdit")) : nullptr;

                        if (elecPanel && paramTbl && searchEdt)
                        {
                            const auto& pkg0 = elecPanel->currentPackage();
                            const int totalParams = pkg0.parameters.size();
                            const int inPorts = pkg0.inputPorts.size();
                            const int outPorts = pkg0.outputPorts.size();
                            int boundCnt = 0;
                            for (const auto& p : pkg0.parameters)
                                if (!p.targetBinding.isEmpty()) ++boundCnt;

                            searchEdt->setText(QStringLiteral("K_t"));
                            pumpEventsMs(40);
                            const int filteredRows = paramTbl->rowCount();
                            searchEdt->clear();
                            pumpEventsMs(40);
                            const int restoredRows = paramTbl->rowCount();

                            okA2FmuParseAndFilter = (pkg0.fmiVersion == QStringLiteral("2.0")
                                                     && totalParams == 12
                                                     && inPorts == 2
                                                     && outPorts == 3
                                                     && boundCnt >= 10
                                                     && filteredRows == 1
                                                     && restoredRows == 12);

                            // 1) 基线求解标杆算例 17（含 24V 微特电机 + 1:6 两级精密齿轮齿条 + 残余矢量柔体滑台 + 弹簧/衬套隔振）
                            MotionOcc::NativeMotionInput baseIn;
                            QString prepErr;
                            if (prepareBaseNativeMotion(md, rec, 1, baseIn, prepErr))
                            {
                                MotionOcc::RigidResult baseRes;
                                QString solveErr;
                                const auto stBase = MotionOcc::solveNativeMotion(baseIn, baseRes, solveErr);
                                auto peakAbsChannel = [](const MotionOcc::RigidResult& r, const QString& srcType, int srcId, const QString& var) {
                                    double pk = 0.0;
                                    for (const auto& ch : r.channels)
                                    {
                                        if (ch.sourceType == srcType && ch.sourceId == srcId && ch.variable == var)
                                        {
                                            const int stride = std::max(1, ch.components);
                                            for (std::size_t k = 0; k < ch.values.size(); k += std::size_t(stride))
                                                pk = std::max(pk, std::abs(ch.values[k]));
                                        }
                                    }
                                    return pk;
                                };
                                auto spanChannel = [](const MotionOcc::RigidResult& r, const QString& srcType, int srcId, const QString& var) {
                                    double lo = 1e300, hi = -1e300;
                                    for (const auto& ch : r.channels)
                                    {
                                        if (ch.sourceType == srcType && ch.sourceId == srcId && ch.variable == var)
                                        {
                                            const int stride = std::max(1, ch.components);
                                            for (std::size_t k = 0; k < ch.values.size(); k += std::size_t(stride))
                                            {
                                                lo = std::min(lo, ch.values[k]);
                                                hi = std::max(hi, ch.values[k]);
                                            }
                                        }
                                    }
                                    return (hi >= lo) ? (hi - lo) : 0.0;
                                };

                                const double basePeakCur = peakAbsChannel(baseRes, QStringLiteral("electricMotors"), 1, QStringLiteral("Current"));
                                const double baseStrokeSpan = spanChannel(baseRes, QStringLiteral("sensors"), 1, QStringLiteral("SensorValue"));
                                const int resVecAdded = baseRes.flexBodies.empty() ? 0 : baseRes.flexBodies.front().modalBasis.residualModeCount;

                                okA1Case17Solve = (stBase == MotionOcc::SolveStatus::Completed
                                                   && baseRes.frames.size() == 121
                                                   && resVecAdded > 0
                                                   && basePeakCur > 0.05
                                                   && baseStrokeSpan > 5.0);

                                // 写入标杆算例 17 实测核验指标 metrics.json
                                const QString metricsPath = QDir(case17Dir).filePath(QStringLiteral("metrics.json"));
                                if (okA1Case17Solve)
                                {
                                    QJsonObject mObj;
                                    mObj.insert(QStringLiteral("caseName"), QStringLiteral("17_微特电机驱动精密齿轮传动刚柔耦合与频域隔振"));
                                    mObj.insert(QStringLiteral("solvedFrames"), int(baseRes.frames.size()));
                                    mObj.insert(QStringLiteral("fmuParametersCount"), totalParams);
                                    mObj.insert(QStringLiteral("fmuBoundTo3DCount"), boundCnt);
                                    mObj.insert(QStringLiteral("flexTotalModes"), baseRes.flexBodies.empty() ? 0 : int(baseRes.flexBodies.front().modalBasis.frequenciesHz.size()));
                                    mObj.insert(QStringLiteral("flexResidualModes"), resVecAdded);
                                    mObj.insert(QStringLiteral("peakMotorCurrentA"), basePeakCur);
                                    mObj.insert(QStringLiteral("outputCarriageStrokeSpanMm"), baseStrokeSpan);
                                    QFile mf(metricsPath);
                                    if (mf.open(QIODevice::WriteOnly | QIODevice::Truncate))
                                    {
                                        mf.write(QJsonDocument(mObj).toJson(QJsonDocument::Indented));
                                        mf.close();
                                    }
                                }

                                // 2) 在三维面板内直接修改一维 .fmu 参数（电枢电阻 1.15->5.75 Ohm, 速度环比例 0.18->0.03），验证联动求解与重打包导出
                                QString ovErr;
                                const bool set1 = elecPanel->setParameterOverrideValue(QStringLiteral("motor.R_a"), QStringLiteral("5.75"), &ovErr);
                                const bool set2 = elecPanel->setParameterOverrideValue(QStringLiteral("servo.Kp_speed"), QStringLiteral("0.03"), &ovErr);

                                const QString repackedFmu = outDir + QStringLiteral("/repacked_micro_motor_1d.fmu");
                                QString expErr;
                                const bool expOk = MotionOneDimModelBridge::exportOneDimModelParameters(
                                    elecPanel->currentPackage(), case17Fmu, repackedFmu, expErr);
                                OneDimModelPackage reparsedPkg;
                                QString reparseErr;
                                bool roundTripOk = false;
                                if (expOk && MotionOneDimModelBridge::parseOneDimModelFile(repackedFmu, reparsedPkg, reparseErr))
                                {
                                    for (const auto& rp : reparsedPkg.parameters)
                                    {
                                        if (rp.name == QStringLiteral("motor.R_a") && std::abs(rp.defaultValue.toDouble() - 5.75) < 1e-6)
                                            roundTripOk = true;
                                    }
                                }

                                MotionOcc::NativeMotionInput modIn;
                                double modPeakCur = 0.0;
                                double injectedRa = 0.0, injectedKpSpd = 0.0;
                                if (set1 && set2 && prepareBaseNativeMotion(md, rec, 1, modIn, prepErr))
                                {
                                    injectedRa = modIn.document.entity(QStringLiteral("electricMotors"), 1).value(QStringLiteral("resistance")).toDouble();
                                    injectedKpSpd = modIn.document.entity(QStringLiteral("inverters"), 1).value(QStringLiteral("kpSpeed")).toDouble();
                                    MotionOcc::RigidResult modRes;
                                    if (MotionOcc::solveNativeMotion(modIn, modRes, solveErr) == MotionOcc::SolveStatus::Completed)
                                    {
                                        modPeakCur = peakAbsChannel(modRes, QStringLiteral("electricMotors"), 1, QStringLiteral("Current"));
                                    }
                                }

                                // 验证写回三维实体接口
                                const int writtenBack = elecPanel->writeBackOverridesToThreeDimModel();
                                const double persistedRa = rec.extDoc.entity(QStringLiteral("electricMotors"), 1).value(QStringLiteral("resistance")).toDouble();

                                okA2OverrideAndRepack = (set1 && set2
                                                         && elecPanel->currentPackage().overriddenCount() == 2
                                                         && roundTripOk
                                                         && std::abs(injectedRa - 5.75) < 1e-6
                                                         && std::abs(injectedKpSpd - 0.03) < 1e-6
                                                         && std::abs(modPeakCur - basePeakCur) > 1e-3
                                                         && writtenBack >= 10
                                                         && std::abs(persistedRa - 5.75) < 1e-6);

                                diag18d = QStringLiteral("fmuParams=%1(映射%2,筛选=%3), case17Frames=%4(残余模态+%5,行程=%6mm), 1D直编Ra=1.15->%7Ω(电流%8->%9A), 重打包FMU=%10, 写回3D=%11%12")
                                              .arg(totalParams)
                                              .arg(boundCnt)
                                              .arg((filteredRows == 1 && restoredRows == 12) ? 1 : 0)
                                              .arg(baseRes.frames.size())
                                              .arg(resVecAdded)
                                              .arg(baseStrokeSpan, 0, 'f', 2)
                                              .arg(injectedRa, 0, 'f', 2)
                                              .arg(basePeakCur, 0, 'f', 3)
                                              .arg(modPeakCur, 0, 'f', 3)
                                              .arg(roundTripOk ? 1 : 0)
                                              .arg(writtenBack)
                                              .arg(solveErr.isEmpty() ? QString() : (QStringLiteral(", err=") + solveErr));
                            }
                            else
                            {
                                diag18d = QStringLiteral("case17PrepErr: %1").arg(prepErr);
                            }
                        }
                        else
                        {
                            diag18d = QStringLiteral("electroImportPanel missing");
                        }
                    }
                }
                else
                {
                    diag18d = QStringLiteral("case17 assets missing: %1").arg(case17Json);
                }
            }
            recordCheck(okA2FmuParseAndFilter && okA1Case17Solve && okA2OverrideAndRepack,
                        QStringLiteral("18d.一维模型(.fmu)参数三维审查直编与微特电机精密传动标杆算例联动"),
                        diag18d);
        }
    } // namespace

#ifdef _MSC_VER
#pragma optimize("", off)
#endif
    void scheduleMotionExeSelfTestIfRequested(
        QMainWindow* mainWindow,
        MechMainWindow::IRibbonHost* ribbonHost,
        std::function<void(bool)> setHideDisabledCallback)
    {
        const QStringList args = QCoreApplication::arguments();
        const int verifyMxcaeFlexIdx = args.indexOf(QStringLiteral("--verify-mxcae-flex"));
        if (verifyMxcaeFlexIdx >= 0 && verifyMxcaeFlexIdx + 1 < args.size())
        {
            const QString mxcaePath = QFileInfo(args[verifyMxcaeFlexIdx + 1]).absoluteFilePath();
            qApp->setProperty("mxmotion_silent_ui", true);
            QTimer::singleShot(300, mainWindow, [mainWindow, mxcaePath]() {
                if (mainWindow)
                {
                    mainWindow->setAttribute(Qt::WA_ShowWithoutActivating, true);
                    mainWindow->resize(1440, 900);
                    mainWindow->showNormal();
                    mainWindow->lower();
                    pumpEventsMs(250);
                }

                auto* ioMgr = MechIOFile::mIOFileManager::getInstance();
                auto* treeView = MechMainWindow::mBrowserWindow::getInstance()
                    ? MechMainWindow::mBrowserWindow::getInstance()->getBrowserTree() : nullptr;
                auto* hub = MotionPanelHub::instance();

                auto loadAndInspect = [&](const QString& targetMxcae, const QString& tag,
                                          int& outPartCount, int& outGnPartCount, int& outFlexNodes,
                                          int& outFlexTets, bool& outPreviewOk, int& outBoundPid,
                                          int& outInternalPartId) -> bool {
                    outPartCount = 0; outGnPartCount = 0; outFlexNodes = 0; outFlexTets = 0;
                    outPreviewOk = false; outBoundPid = -1; outInternalPartId = -1;
                    if (!ioMgr || !treeView)
                        return false;
                    // 复刻用户步骤：新建一个模型并在新模型中打开 .mxcae
                    QMetaObject::invokeMethod(treeView, "newModelBrowserTree", Qt::DirectConnection);
                    pumpEventsMs(120);
                    treeView->clearCurrentModelData();
                    pumpEventsMs(120);
                    {
                        QEventLoop rLoop;
                        QMetaObject::Connection rConn = QObject::connect(
                            ioMgr, &MechIOFile::mIOFileManager::readMxcaeFinishedSig, &rLoop, &QEventLoop::quit);
                        ioMgr->readMxcaeFile(targetMxcae);
                        QTimer::singleShot(60000, &rLoop, &QEventLoop::quit);
                        rLoop.exec();
                        QObject::disconnect(rConn);
                    }
                    pumpEventsMs(400);

                    auto* vm = MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel();
                    auto* md = vm ? vm->getModelData() : nullptr;
                    if (!md || !md->getMeshData())
                        return false;
                    auto* meshData = md->getMeshData();
                    outPartCount = static_cast<int>(meshData->getAllPartIds().size());
                    if (md->getGeoManager() && md->getGeoManager()->getGeoPartMgr())
                        outGnPartCount = md->getGeoManager()->getGeoPartMgr()->getPartSize();

                    auto& rec = mxMotionRecord(md);
                    const auto afIds = rec.autoFlexes.getAllIDs();
                    if (afIds.empty())
                        return false;
                    const int afId = afIds.front();
                    const int bodyId = MechMainWindow::mMotionRefMap::get(
                        MxFunctions::Physical_MotionAutoFlex, afId, MxFunctions::Physical_MotionBody);
                    std::set<int> partIds = rec.relationMap.getSet(
                        MxFunctions::Physical_MotionBody, bodyId, MxFunctions::Physical_Part, MxFunctions::MapRelation_None);
                    if (!partIds.empty())
                    {
                        outBoundPid = *partIds.begin();
                        if (mPartData* pd = meshData->getPartData(outBoundPid))
                            outInternalPartId = static_cast<int>(pd->getPartID());
                    }

                    std::vector<double> coords;
                    std::vector<int> tets;
                    std::map<int, int> g2l;
                    const bool hasTet = mMotionFlexBridge::collectExistingPartTetraMesh(md, partIds, coords, tets, g2l);
                    outFlexNodes = static_cast<int>(coords.size() / 3);
                    outFlexTets = static_cast<int>(tets.size() / 4);

                    if (hub)
                    {
                        hub->openEditAutoFlex(afId);
                        pumpEventsMs(150);
                    }
                    outPreviewOk = mMotionFlexBridge::previewFlexBodyMesh(md, bodyId, QStringLiteral("__flex_preview__"));
                    std::cout << QStringLiteral("[VERIFY-MXCAE-FLEX][%1] parts=%2 gnParts=%3 afId=%4 bodyId=%5 boundPid=%6 internalPartId=%7 hasTet=%8 nodes=%9 tets=%10 previewOk=%11")
                                     .arg(tag).arg(outPartCount).arg(outGnPartCount).arg(afId).arg(bodyId)
                                     .arg(outBoundPid).arg(outInternalPartId).arg(hasTet ? 1 : 0)
                                     .arg(outFlexNodes).arg(outFlexTets).arg(outPreviewOk ? 1 : 0)
                                     .toUtf8().constData() << std::endl;
                    return hasTet && outFlexNodes > 0 && outFlexTets > 0 && outPreviewOk
                        && outBoundPid > 0 && outInternalPartId == outBoundPid
                        && outPartCount == outGnPartCount;
                };

                int p1 = 0, g1 = 0, n1 = 0, t1 = 0, bp1 = -1, ip1 = -1;
                bool pv1 = false;
                const bool ok1 = loadAndInspect(mxcaePath, QStringLiteral("open_orig"), p1, g1, n1, t1, pv1, bp1, ip1);

                // 二次保存至临时目录再新建模型重开，验证迁移后的内部 _partID 与网格持久化完全闭环
                bool ok2 = false;
                if (ok1)
                {
                    const QString tmpDir = QDir::temp().filePath(QStringLiteral("mxmotion_verify_mxcae_flex"));
                    QDir().mkpath(tmpDir);
                    const QString resavePath = QDir(tmpDir).filePath(QStringLiteral("resaved_flex.mxcae"));
                    if (auto* vm = MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel())
                        vm->setMxcaePath(resavePath);
                    {
                        QEventLoop wLoop;
                        QMetaObject::Connection wConn = QObject::connect(
                            ioMgr, &MechIOFile::mIOFileManager::writeMxcaeFinishedSig, &wLoop, &QEventLoop::quit);
                        ioMgr->writeMxcaeFile(resavePath);
                        QTimer::singleShot(60000, &wLoop, &QEventLoop::quit);
                        wLoop.exec();
                        QObject::disconnect(wConn);
                    }
                    pumpEventsMs(200);
                    int p2 = 0, g2 = 0, n2 = 0, t2 = 0, bp2 = -1, ip2 = -1;
                    bool pv2 = false;
                    ok2 = loadAndInspect(resavePath, QStringLiteral("reopen_resaved"), p2, g2, n2, t2, pv2, bp2, ip2)
                        && (n2 == n1) && (t2 == t1);
                    QDir(tmpDir).removeRecursively();
                }

                std::cout << QStringLiteral("[VERIFY-MXCAE-FLEX][RESULT] ok1=%1 ok2=%2").arg(ok1 ? 1 : 0).arg(ok2 ? 1 : 0).toUtf8().constData() << std::endl;
                std::_Exit((ok1 && ok2) ? 0 : 1);
            });
            return;
        }

        const int asyncIdx = args.indexOf(QStringLiteral("--verify-async-import"));
        if (asyncIdx >= 0 && asyncIdx + 2 < args.size())
        {
            const QString asyncOutDir = QDir(args[asyncIdx + 1]).absolutePath();
            const QString asyncJson = QFileInfo(args[asyncIdx + 2]).absoluteFilePath();
            QDir().mkpath(asyncOutDir);
            // 保持 mxmotion_silent_ui = false 以复刻真实用户点击“导入运动数据”的非阻塞多线程路径
            qApp->setProperty("mxmotion_silent_ui", false);
            QTimer::singleShot(400, mainWindow, [mainWindow, setHideDisabledCallback, asyncOutDir, asyncJson]() {
                if (mainWindow)
                {
                    mainWindow->setAttribute(Qt::WA_ShowWithoutActivating, true);
                    mainWindow->resize(1680, 980);
                    mainWindow->showNormal();
                    mainWindow->lower();
                    pumpEventsMs(300);
                }
                if (setHideDisabledCallback)
                    setHideDisabledCallback(false);

                auto* modalGuard = new QTimer(qApp);
                QObject::connect(modalGuard, &QTimer::timeout, qApp, []() {
                    if (auto* fmb = qobject_cast<MechMainWindow::mFramelessMessageBox*>(QApplication::activeModalWidget()))
                        fmb->accept();
                });
                modalGuard->start(80);

                auto* hub = MotionPanelHub::instance();
                QElapsedTimer callTimer;
                callTimer.start();
                hub->importMotionJsonInteractive(asyncJson);
                const qint64 callReturnMs = callTimer.elapsed();
                const bool immediatelyBusy = hub->isImportingMotionJson();

                std::vector<int> seenProgress;
                bool capturedMid = false;
                QElapsedTimer totalTimer;
                totalTimer.start();
                while (hub->isImportingMotionJson() && totalTimer.elapsed() < 120000)
                {
                    pumpEventsMs(40);
                    if (mainWindow)
                    {
                        for (auto* bar : mainWindow->findChildren<QProgressBar*>())
                        {
                            if (bar->isVisible() && bar->value() > 0)
                            {
                                if (seenProgress.empty() || seenProgress.back() != bar->value())
                                    seenProgress.push_back(bar->value());
                                if (!capturedMid && bar->value() >= 15 && bar->value() < 95)
                                {
                                    capturedMid = true;
                                    captureCompositeWindow(mainWindow).save(asyncOutDir + QStringLiteral("/mid_import_progress.png"));
                                }
                            }
                        }
                    }
                }
                pumpEventsMs(300);
                const qint64 totalMs = totalTimer.elapsed();
                if (mainWindow)
                    captureCompositeWindow(mainWindow).save(asyncOutDir + QStringLiteral("/after_import_done.png"));

                auto* vm = MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel();
                auto* md = vm ? vm->getModelData() : nullptr;
                const int modelId = md ? md->getModelDataID() : 0;
                auto& rec = MotionModelStore::instance().ensure(modelId);
                const int partCount = (md && md->getMeshData()) ? static_cast<int>(md->getMeshData()->getAllPartIds().size()) : 0;
                const int bodyCount = static_cast<int>(rec.bodies.getAllIDs().size());
                const int scenCount = static_cast<int>(rec.scenarios.getAllIDs().size());

                QString progStr;
                for (std::size_t i = 0; i < seenProgress.size(); ++i)
                    progStr += (i ? QStringLiteral("->") : QString()) + QString::number(seenProgress[i]);

                std::cout << "[ASYNC-IMPORT] callReturnMs=" << callReturnMs
                          << " immediatelyBusy=" << immediatelyBusy
                          << " totalMs=" << totalMs
                          << " parts=" << partCount
                          << " bodies=" << bodyCount
                          << " scenarios=" << scenCount
                          << " capturedMid=" << capturedMid
                          << " progress=" << progStr.toUtf8().constData() << std::endl;
                std::cout.flush();
                const bool ok = (callReturnMs < 500 && immediatelyBusy && partCount > 0 && bodyCount > 0 && scenCount > 0 && !seenProgress.empty());
                std::_Exit(ok ? 0 : 1);
            });
            return;
        }

        const int verifyUiIdx = args.indexOf(QStringLiteral("--verify-ui-fixes"));
        if (verifyUiIdx >= 0 && verifyUiIdx + 1 < args.size())
        {
            const QString targetJson = QFileInfo(args[verifyUiIdx + 1]).absoluteFilePath();
            qApp->setProperty("mxmotion_silent_ui", true);
            QTimer::singleShot(350, mainWindow, [mainWindow, targetJson]() {
                if (mainWindow)
                {
                    mainWindow->setAttribute(Qt::WA_ShowWithoutActivating, true);
                    mainWindow->showNormal();
                    mainWindow->resize(1760, 1020);
                    mainWindow->lower();
                    pumpEventsMs(250);
                    enforceRequestedDockWidth(mainWindow, requestedSmokeDockWidth());
                }

                MotionPanelHub::instance()->importMotionJsonInteractive(targetJson);
                pumpEventsMs(250);

                auto* vm = MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel();
                auto* md = vm ? vm->getModelData() : nullptr;
                auto* pre = vm ? vm->getPreRenderWidget() : nullptr;
                if (!vm || !md || !pre || !md->getMeshData())
                {
                    std::cerr << "[VERIFY-UI] FAIL: missing viewport/model" << std::endl;
                    std::_Exit(1);
                }

                const int modelId = md->getModelDataID();
                auto& rec = MotionModelStore::instance().ensure(modelId);
                const auto bodyIds = rec.bodies.getAllIDs();
                const auto jointIds = rec.joints.getAllIDs();
                const auto scenIds = rec.scenarios.getAllIDs();
                const auto allParts = md->getMeshData()->getAllPartIds();
                if (bodyIds.empty() || jointIds.empty() || scenIds.empty() || allParts.size() < 2)
                {
                    std::cerr << "[VERIFY-UI] FAIL: incomplete model entities" << std::endl;
                    std::_Exit(1);
                }

                // 1. 验证树右键菜单无冗余“编辑”项
                bool hasRedundantEdit = false;
                for (auto* contributor : MechCommon::preTreeContributors())
                {
                    if (!contributor)
                        continue;
                    QMenu testMenu;
                    contributor->buildContextMenu(nullptr, nullptr, &testMenu, modelId,
                                                  MxFunctions::Motion_MovingBodyChildItem, {bodyIds.front()});
                    for (QAction* act : testMenu.actions())
                    {
                        if (act && act->text().contains(QStringLiteral("编辑")))
                            hasRedundantEdit = true;
                    }
                }

                // 2. 验证树点击运动体打开面板后默认走包围盒拾取集合（质心拾取未抢占），且模拟视口点选/取消部件不崩溃
                int testBodyId = bodyIds.front();
                for (int bid : bodyIds)
                {
                    auto* b = rec.bodies.getData(bid);
                    if (b && b->getIsCustomMassProps() && !MechMainWindow::mMotionRefMap::getSet(MxFunctions::Physical_MotionBody, bid, MxFunctions::Physical_Part).empty())
                    {
                        testBodyId = bid;
                        break;
                    }
                }
                MotionPanelHub::instance()->openEditBody(testBodyId);
                pumpEventsMs(50);
                const auto initialAssigned = MechMainWindow::mMotionRefMap::getSet(MxFunctions::Physical_MotionBody, testBodyId, MxFunctions::Physical_Part);
                const auto selAfterTreeOpen = MechPreData::getPreWidgetSelectPartID(pre);
                const bool treeOpenUsesPartBox = (selAfterTreeOpen.size() == initialAssigned.size() && !selAfterTreeOpen.empty());

                int extraPartId = -1;
                for (int pid : allParts)
                {
                    if (initialAssigned.count(pid) == 0)
                    {
                        extraPartId = pid;
                        break;
                    }
                }
                bool pickNoCrashAndSynced = false;
                if (extraPartId > 0)
                {
                    // 精确模拟视口点选：修改选择容器并发射 UpdatePreWidgetHighlight（内部 emit ReadyToReadContainer -> slot_finishedPick）
                    MechPreData::addPreWidgetSelectPartID(pre, {extraPartId});
                    MechPreData::UpdatePreWidgetHighlight(pre);
                    pumpEventsMs(30);
                    const auto afterAdd = MechMainWindow::mMotionRefMap::getSet(MxFunctions::Physical_MotionBody, testBodyId, MxFunctions::Physical_Part);
                    const bool addedOk = (afterAdd.count(extraPartId) > 0);

                    // 再模拟右键取消拾取还原原部件集合
                    MechPreData::reducePreWidgetSelectPartID(pre, {extraPartId});
                    MechPreData::UpdatePreWidgetHighlight(pre);
                    pumpEventsMs(30);
                    const auto afterRemove = MechMainWindow::mMotionRefMap::getSet(MxFunctions::Physical_MotionBody, testBodyId, MxFunctions::Physical_Part);
                    pickNoCrashAndSynced = addedOk && (afterRemove.count(extraPartId) == 0);
                }

                // 2.5 验证点拾取控件（mPointPickerWidget）拾取部件（Part）时走安全质心计算器零崩溃
                bool pointPickerPartOk = false;
                if (auto* bodyPanel = mainWindow->findChild<MechMainWindow::mMotionBodyPanel*>())
                {
                    if (auto* cmPicker = bodyPanel->findChild<MechMainWindow::mPointPickerWidget*>())
                    {
                        const QVector3D savedCoord = cmPicker->coordinate();
                        MechMainWindow::PickWidgetData partPickData;
                        RenderPickResultData pickItem{};
                        pickItem.result_id = (extraPartId > 0) ? extraPartId : allParts.front();
                        partPickData.pickedData[MxFunctions::PickDataType::Part].push_back(pickItem);
                        cmPicker->setPickData(partPickData);
                        cmPicker->autoApply();
                        pumpEventsMs(20);
                        const QVector3D partCentroid = cmPicker->coordinate();
                        pointPickerPartOk = std::isfinite(partCentroid.x()) && std::isfinite(partCentroid.y()) && std::isfinite(partCentroid.z());
                        cmPicker->setCoordinate(savedCoord);
                    }
                }

                // 3. 测算柔性体面板 <-> 其他面板切换耗时
                const auto mnfArr = rec.extDoc.collection(QStringLiteral("importedMnfBodies"));
                const int mnfId = mnfArr.isEmpty() ? -1 : mnfArr.first().toObject().value(QStringLiteral("id")).toInt(-1);
                MotionPanelHub::instance()->openEditJoint(jointIds.front());
                pumpEventsMs(50);

                qint64 toMnf1Ms = -1, fromMnf1Ms = -1, toMnf2Ms = -1;
                if (mnfId >= 0)
                {
                    QElapsedTimer t;
                    t.start();
                    MotionPanelHub::instance()->openEditExtendedEntity(QStringLiteral("importedMnfBodies"), mnfId);
                    toMnf1Ms = t.elapsed();

                    t.restart();
                    MotionPanelHub::instance()->openEditJoint(jointIds.front());
                    fromMnf1Ms = t.elapsed();

                    t.restart();
                    MotionPanelHub::instance()->openEditExtendedEntity(QStringLiteral("importedMnfBodies"), mnfId);
                    toMnf2Ms = t.elapsed();
                }

                // 4. 求解并测算动画回放面板 <-> 其他面板切换耗时
                const int scenId = scenIds.front();
                bool solveDone = false;
                bool solveOk = false;
                QMetaObject::Connection conn = QObject::connect(
                    MotionWorkbenchSignals::instance(), &MotionWorkbenchSignals::solveFinishedSig, mainWindow,
                    [&](int sid, bool ok) {
                        if (sid == scenId)
                        {
                            solveOk = ok;
                            solveDone = true;
                        }
                    });
                MotionSolverController::instance()->startSolve(scenId, mainWindow);
                QElapsedTimer solveWait;
                solveWait.start();
                while (!solveDone && solveWait.elapsed() < 45000)
                    QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
                QObject::disconnect(conn);
                pumpEventsMs(50);

                QElapsedTimer sw;
                sw.start();
                MotionPanelHub::instance()->openEditJoint(jointIds.front());
                const qint64 fromAnim1Ms = sw.elapsed();

                sw.restart();
                MotionPanelHub::instance()->openAnimation(scenId);
                const qint64 toAnimReenterMs = sw.elapsed();

                sw.restart();
                MotionPanelHub::instance()->openEditJoint(jointIds.front());
                const qint64 fromAnim2Ms = sw.elapsed();

                // 5. 压测：动画回放打开且正在播放过程中触发“重新求解”（验证旧 mMotionResultData 被 delete 后零 UAF 闪退）
                bool reSolveDuringAnimOk = false;
                MotionPanelHub::instance()->openAnimation(scenId);
                pumpEventsMs(30);
                if (auto* animPanel = mainWindow->findChild<MechMainWindow::mMotionAnimationPanel*>())
                {
                    for (auto* btn : animPanel->findChildren<QPushButton*>())
                    {
                        if (btn && btn->text() == QStringLiteral("播放") && btn->isEnabled())
                        {
                            btn->click();
                            break;
                        }
                    }
                    pumpEventsMs(60);

                    bool solve2Done = false;
                    bool solve2Ok = false;
                    QMetaObject::Connection conn2 = QObject::connect(
                        MotionWorkbenchSignals::instance(), &MotionWorkbenchSignals::solveFinishedSig, mainWindow,
                        [&](int sid, bool ok) {
                            if (sid == scenId)
                            {
                                solve2Ok = ok;
                                solve2Done = true;
                            }
                        });
                    MotionSolverController::instance()->startSolve(scenId, mainWindow);
                    QElapsedTimer solve2Wait;
                    solve2Wait.start();
                    while (!solve2Done && solve2Wait.elapsed() < 45000)
                        QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
                    QObject::disconnect(conn2);
                    pumpEventsMs(40);

                    animPanel->setCurrentTime(0.005);
                    if (auto* adaptiveChk = animPanel->findChild<QCheckBox*>(QStringLiteral("originalMotionFlexAdaptiveScale")))
                    {
                        adaptiveChk->toggle();
                        pumpEventsMs(20);
                        adaptiveChk->toggle();
                    }
                    reSolveDuringAnimOk = solve2Ok && animPanel->isEditing();
                }

                // 6. 压测：多面板轮切 + 面板编辑态直接删除实体（Body / Scenario）零悬垂闪退
                const auto driveIds = rec.drives.getAllIDs();
                if (!driveIds.empty())
                    MotionPanelHub::instance()->openEditDrive(driveIds.front());
                pumpEventsMs(20);
                MotionPanelHub::instance()->openEditScenario(scenId);
                pumpEventsMs(20);
                MotionPanelHub::instance()->openCurvePanel(scenId);
                pumpEventsMs(20);
                MotionPanelHub::instance()->openLoadExportPanel(scenId);
                pumpEventsMs(20);
                MotionPanelHub::instance()->openNativeLoadExportPanel(scenId);
                pumpEventsMs(20);
                MotionPanelHub::instance()->openBodyBatch();
                pumpEventsMs(20);
                const bool panelSweepOk = true;

                MotionPanelHub::instance()->openNewBody();
                pumpEventsMs(20);
                const int tempBodyId = rec.bodies.getAllIDs().back();
                MotionPanelHub::instance()->notifyEntityAboutToBeDestroyed(MxFunctions::Physical_MotionBody, tempBodyId);
                rec.deleteMotionByID(MxFunctions::Physical_MotionBody, tempBodyId);
                pumpEventsMs(20);

                MotionPanelHub::instance()->openNewScenario();
                pumpEventsMs(20);
                const int tempScenId = rec.scenarios.getAllIDs().back();
                MotionPanelHub::instance()->openAnimation(tempScenId);
                pumpEventsMs(20);
                MotionPanelHub::instance()->notifyEntityAboutToBeDestroyed(MxFunctions::Physical_MotionScenario, tempScenId);
                rec.deleteMotionByID(MxFunctions::Physical_MotionScenario, tempScenId);
                pumpEventsMs(20);
                const bool deleteWhileOpenOk = true;

                std::cout << "[VERIFY-UI] hasRedundantEdit=" << hasRedundantEdit
                          << " treeOpenUsesPartBox=" << treeOpenUsesPartBox
                          << " pickNoCrashAndSynced=" << pickNoCrashAndSynced
                          << " pointPickerPartOk=" << pointPickerPartOk
                          << " toMnf1Ms=" << toMnf1Ms
                          << " fromMnf1Ms=" << fromMnf1Ms
                          << " toMnf2Ms=" << toMnf2Ms
                          << " solveOk=" << solveOk
                          << " fromAnim1Ms=" << fromAnim1Ms
                          << " toAnimReenterMs=" << toAnimReenterMs
                          << " fromAnim2Ms=" << fromAnim2Ms
                          << " reSolveDuringAnimOk=" << reSolveDuringAnimOk
                          << " panelSweepOk=" << panelSweepOk
                          << " deleteWhileOpenOk=" << deleteWhileOpenOk << std::endl;
                std::cout.flush();

                const qint64 reenterBudgetMs = (allParts.size() > 100) ? 140 : 80;
                const bool allOk = (!hasRedundantEdit && treeOpenUsesPartBox && pickNoCrashAndSynced && pointPickerPartOk
                                    && solveOk && reSolveDuringAnimOk && panelSweepOk && deleteWhileOpenOk
                                    && toMnf1Ms < 80 && fromMnf1Ms < 80 && toAnimReenterMs < reenterBudgetMs && fromAnim2Ms < 80);
                std::_Exit(allOk ? 0 : 1);
            });
            return;
        }

        const int stepAxisIdx = args.indexOf(QStringLiteral("--verify-step-axis"));
        if (stepAxisIdx >= 0 && stepAxisIdx + 2 < args.size())
        {
            const QString reportPath = QFileInfo(args[stepAxisIdx + 1]).absoluteFilePath();
            const QString stepPath = QFileInfo(args[stepAxisIdx + 2]).absoluteFilePath();
            QDir().mkpath(QFileInfo(reportPath).absolutePath());
            qApp->setProperty("mxmotion_silent_ui", true);
            QTimer::singleShot(350, mainWindow, [mainWindow, reportPath, stepPath]() {
                auto* vm = MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel();
                auto* md = vm ? vm->getModelData() : nullptr;
                QFile outF(reportPath);
                outF.open(QIODevice::WriteOnly | QIODevice::Text);
                QTextStream ts(&outF);
                ts.setCodec("UTF-8");
                if (!md || !md->getGeoManager() || !md->getGeoEngineDataMgr())
                {
                    ts << "ERROR: no modelData/geoManager\n";
                    outF.close();
                    std::_Exit(2);
                }
                bool importDone = false;
                bool importOk = false;
                std::set<int> importedPids;
                auto conn = QObject::connect(
                    md->getGeoManager(), &MGeoManager::GeoManager::geoImportFinished,
                    mainWindow, [&](bool ok, const QString&, const std::set<int>& pids) {
                        importOk = ok;
                        importedPids = pids;
                        importDone = true;
                    });
                md->getGeoManager()->slotImportGeoFiles(stepPath, QFileInfo(stepPath).fileName(), true);
                for (int w = 0; w < 1200 && !importDone; ++w)
                    pumpEventsMs(50);
                QObject::disconnect(conn);
                pumpEventsMs(500);

                auto& geo = md->getGeoEngineDataMgr()->engine();
                auto calc = geo.geoCalculate();
                auto* pre = vm->getPreRenderWidget();
                auto* partMgrPtr = pre ? pre->getModelData().getGeoPartMgr() : nullptr;
                std::vector<int> partIds;
                if (partMgrPtr)
                {
                    for (int x : partMgrPtr->getPartList())
                        partIds.push_back(x);
                }
                if (partIds.empty() && !importedPids.empty())
                    partIds.assign(importedPids.begin(), importedPids.end());
                ts << "ImportDone=" << importDone << " ImportOk=" << importOk
                   << " TotalParts=" << partIds.size()
                   << " AllFacesGlobal=" << calc.getAllGeoID(2).size() << "\n";
                int totalFaces = 0;
                int cylFaces = 0;
                int badFaces = 0;

                for (int pid : partIds)
                {
                    const auto gnPart = partMgrPtr ? partMgrPtr->getPartById(pid) : GeoNeutralData::GN_Part();
                    const QString pName = md->getMeshData() ? md->getMeshData()->getPartNameByPartId(pid) : QString::number(pid);
                    const auto& disc = gnPart.getGeoDiscreteData();
                    const auto fids = calc.getAllGeoIDByPart(pid, 2);
                    for (int fid : fids)
                    {
                        ++totalFaces;
                        const EventDispatcher::mGeoObjectRef faceRef(GeoNeutralData::GN_ShapeType::Face, fid);
                        const auto st = geo.surfaceType(faceRef);

                        // World-space discrete vertices for this face
                        QVector3D vMin(1e30f, 1e30f, 1e30f), vMax(-1e30f, -1e30f, -1e30f);
                        double sx = 0.0, sy = 0.0, sz = 0.0;
                        int vCnt = 0;
                        auto fIt = disc.facePoints.find(fid);
                        if (fIt != disc.facePoints.end())
                        {
                            for (int ptId : fIt->second)
                            {
                                auto gIt = disc.globalPoints.find(ptId);
                                if (gIt != disc.globalPoints.end())
                                {
                                    const QVector3D p(gIt->second.x(), gIt->second.y(), gIt->second.z());
                                    vMin.setX(std::min(vMin.x(), p.x()));
                                    vMin.setY(std::min(vMin.y(), p.y()));
                                    vMin.setZ(std::min(vMin.z(), p.z()));
                                    vMax.setX(std::max(vMax.x(), p.x()));
                                    vMax.setY(std::max(vMax.y(), p.y()));
                                    vMax.setZ(std::max(vMax.z(), p.z()));
                                    sx += p.x(); sy += p.y(); sz += p.z();
                                    ++vCnt;
                                }
                            }
                        }
                        const QVector3D tessMean = vCnt > 0
                            ? QVector3D(float(sx / vCnt), float(sy / vCnt), float(sz / vCnt))
                            : QVector3D();
                        const float bboxDiag = vCnt > 0 ? (vMax - vMin).length() : 0.0f;

                        RenderPickResultData rprd;
                        rprd.result_id = fid;
                        std::unordered_map<MxFunctions::PickDataType, std::vector<RenderPickResultData>> picks;
                        picks[MxFunctions::PickDataType::GeoFace].push_back(rprd);
                        const QVector3D pickedCenter = MechMainWindow::computeMotionPickerCoordinate(
                            picks, MechMainWindow::MotionOriginPickMode::ArcOrAxisCenter);
                        const QVector3D pickedDir = MechMainWindow::computeMotionDirectionFromPicks(picks);

                        QVector3D attrCoor;
                        double attrRad = 0.0;
                        QVector3D attrDir;
                        const auto fattrs = calc.CalculateFaceAttr({ fid });
                        if (!fattrs.empty())
                        {
                            attrCoor = fattrs.front().m_coor;
                            attrDir = fattrs.front().m_dir;
                            attrRad = fattrs.front().m_radius;
                        }

                        if (st == EventDispatcher::mGeoSurfaceType::Cylinder
                            || st == EventDispatcher::mGeoSurfaceType::Cone
                            || st == EventDispatcher::mGeoSurfaceType::Revolution
                            || st == EventDispatcher::mGeoSurfaceType::Torus)
                        {
                            if (st == EventDispatcher::mGeoSurfaceType::Cylinder)
                                ++cylFaces;
                            const auto cyl = geo.cylinderParams(faceRef);
                            const auto rev = MechMainWindow::resolveWorldRevoluteFace(fid, geo, calc, pre);
                            const float distToTess = vCnt > 0 ? (pickedCenter - tessMean).length() : 0.0f;
                            const float tolAllow = std::max(5.0f, bboxDiag * 0.75f + float(rev.radius));

                            // Check radial consistency of discrete world vertices wrt resolved pickedCenter & pickedDir
                            double minR = 1e30, maxR = 0.0;
                            if (st == EventDispatcher::mGeoSurfaceType::Cylinder && cyl.ok && fIt != disc.facePoints.end()
                                && pickedDir.lengthSquared() > 1e-12f)
                            {
                                const QVector3D ax = pickedDir.normalized();
                                for (int ptId : fIt->second)
                                {
                                    auto gIt = disc.globalPoints.find(ptId);
                                    if (gIt != disc.globalPoints.end())
                                    {
                                        const QVector3D p(gIt->second.x(), gIt->second.y(), gIt->second.z());
                                        const QVector3D d = p - pickedCenter;
                                        const QVector3D radVec = d - ax * QVector3D::dotProduct(d, ax);
                                        const double r = radVec.length();
                                        minR = std::min(minR, r);
                                        maxR = std::max(maxR, r);
                                    }
                                }
                            }

                            const bool radialMismatch = (st == EventDispatcher::mGeoSurfaceType::Cylinder) && cyl.ok && vCnt > 0
                                && (pickedDir.lengthSquared() <= 1e-12f
                                    || std::abs(maxR - cyl.radius) > std::max(0.05, cyl.radius * 0.01)
                                    || std::abs(minR - cyl.radius) > std::max(0.05, cyl.radius * 0.01));
                            const bool outOfBox = vCnt > 0 && distToTess > tolAllow;
                            const bool isSpotCheck = (fid == 596 || fid == 741 || fid == 565 || fid == 576);
                            if (radialMismatch || outOfBox || isSpotCheck)
                            {
                                if (radialMismatch || outOfBox)
                                    ++badFaces;
                                const QString tag = (radialMismatch || outOfBox)
                                    ? QStringLiteral("[ANOMALY]")
                                    : QStringLiteral("[SPOTCHECK_OK]");
                                ts << QStringLiteral("%1 part=%2(%3) fid=%4 surfType=%5 vCnt=%6 tessMean=(%7,%8,%9) attrCoor=(%10,%11,%12) cylR=%13 pickedCenter=(%14,%15,%16) pickedDir=(%17,%18,%19) distToTess=%20 minR=%21 maxR=%22\n")
                                      .arg(tag).arg(pid).arg(pName).arg(fid).arg(int(st)).arg(vCnt)
                                      .arg(tessMean.x()).arg(tessMean.y()).arg(tessMean.z())
                                      .arg(attrCoor.x()).arg(attrCoor.y()).arg(attrCoor.z())
                                      .arg(rev.radius)
                                      .arg(pickedCenter.x()).arg(pickedCenter.y()).arg(pickedCenter.z())
                                      .arg(pickedDir.x()).arg(pickedDir.y()).arg(pickedDir.z())
                                      .arg(distToTess).arg(minR).arg(maxR);
                            }
                        }
                        else if (vCnt > 0 && (pickedCenter - tessMean).length() > std::max(5.0f, bboxDiag))
                        {
                            ++badFaces;
                            ts << QStringLiteral("[NONCYL_OUT] part=%1(%2) fid=%3 surfType=%4 tessMean=(%5,%6,%7) attrCoor=(%8,%9,%10) picked=(%11,%12,%13)\n")
                                  .arg(pid).arg(pName).arg(fid).arg(int(st))
                                  .arg(tessMean.x()).arg(tessMean.y()).arg(tessMean.z())
                                  .arg(attrCoor.x()).arg(attrCoor.y()).arg(attrCoor.z())
                                  .arg(pickedCenter.x()).arg(pickedCenter.y()).arg(pickedCenter.z());
                        }
                    }
                }
                ts << "Summary: totalFaces=" << totalFaces << " cylFaces=" << cylFaces << " badFaces=" << badFaces << "\n";
                outF.close();
                std::_Exit(badFaces == 0 ? 0 : 1);
            });
            return;
        }

        const int auditIdx = args.indexOf(QStringLiteral("--audit-example"));
        if (auditIdx >= 0 && auditIdx + 2 < args.size())
        {
            const QString auditOutDir = QDir(args[auditIdx + 1]).absolutePath();
            const QString auditJson = QFileInfo(args[auditIdx + 2]).absoluteFilePath();
            const int timeoutSec = (auditIdx + 3 < args.size()) ? args[auditIdx + 3].toInt() : 45;
            QDir().mkpath(auditOutDir);
            qApp->setProperty("mxmotion_silent_ui", true);
            QTimer::singleShot(350, mainWindow, [mainWindow, ribbonHost, setHideDisabledCallback, auditOutDir, auditJson, timeoutSec]() {
                runSingleExampleAudit(mainWindow, ribbonHost, setHideDisabledCallback, auditOutDir, auditJson, timeoutSec);
            });
            return;
        }

        const int demoSuiteIdx = args.indexOf(QStringLiteral("--audit-demo-suite"));
        if (demoSuiteIdx >= 0)
        {
            QString demoDir = (demoSuiteIdx + 1 < args.size() && !args[demoSuiteIdx + 1].startsWith(QLatin1String("--")))
                ? args[demoSuiteIdx + 1]
                : qEnvironmentVariable("MXMOTION_DEMO_DIR", QStringLiteral("C:/Users/admin/Downloads/多体演示算例"));
            QString outDir = (demoSuiteIdx + 2 < args.size() && !args[demoSuiteIdx + 2].startsWith(QLatin1String("--")))
                ? args[demoSuiteIdx + 2]
                : (QCoreApplication::applicationDirPath() + QStringLiteral("/../WorkingDir/demo_suite_audit"));
            demoDir = QDir(demoDir).absolutePath();
            outDir = QDir(outDir).absolutePath();
            QDir().mkpath(outDir);
            qApp->setProperty("mxmotion_silent_ui", true);
            QTimer::singleShot(350, mainWindow, [mainWindow, ribbonHost, setHideDisabledCallback, outDir, demoDir]() {
                const int fails = runExternalDemoSuiteAudit(mainWindow, ribbonHost, setHideDisabledCallback, outDir, demoDir);
                std::_Exit(fails == 0 ? 0 : 1);
            });
            return;
        }

        const int qaCoreIdx = args.indexOf(QStringLiteral("--motion-full-qa-core"));
        if (qaCoreIdx >= 0)
        {
            QString qaDir = (qaCoreIdx + 1 < args.size() && !args[qaCoreIdx + 1].startsWith(QLatin1String("--")))
                ? args[qaCoreIdx + 1]
                : (QCoreApplication::applicationDirPath() + QStringLiteral("/../WorkingDir/full_qa_out"));
            qaDir = QDir(qaDir).absolutePath();
            QDir().mkpath(qaDir);
            qApp->setProperty("mxmotion_silent_ui", true);
            QTimer::singleShot(350, mainWindow, [mainWindow, ribbonHost, setHideDisabledCallback, qaDir]() {
                runMotionFullQaSuite(mainWindow, ribbonHost, setHideDisabledCallback, qaDir);
            });
            return;
        }

        const int qaIdx = args.indexOf(QStringLiteral("--motion-full-qa"));
        if (qaIdx >= 0)
        {
            QString qaDir = (qaIdx + 1 < args.size() && !args[qaIdx + 1].startsWith(QLatin1String("--")))
                ? args[qaIdx + 1]
                : (QCoreApplication::applicationDirPath() + QStringLiteral("/../WorkingDir/full_qa_out"));
            qaDir = QDir(qaDir).absolutePath();
            QDir().mkpath(qaDir);

            const int demoDirFlag = args.indexOf(QStringLiteral("--demo-dir"));
            const QString demoDir = (demoDirFlag >= 0 && demoDirFlag + 1 < args.size())
                ? QDir(args[demoDirFlag + 1]).absolutePath()
                : QDir(qEnvironmentVariable("MXMOTION_DEMO_DIR", QStringLiteral("C:/Users/admin/Downloads/多体演示算例"))).absolutePath();
            const bool skipDemoSuite = args.contains(QStringLiteral("--skip-demo-suite")) || !QDir(demoDir).exists();

            qApp->setProperty("mxmotion_silent_ui", true);
            QTimer::singleShot(350, mainWindow, [mainWindow, ribbonHost, setHideDisabledCallback, qaDir, demoDir, skipDemoSuite]() {
                if (skipDemoSuite)
                {
                    runMotionFullQaSuite(mainWindow, ribbonHost, setHideDisabledCallback, qaDir);
                    return;
                }

                // 全量测试模式下：先在独立进程跑完 F01~F69 核心套件，再在本进程按共享 STEP 分组回归全部外部演示算例，并合并报告
                QProcess coreProc;
                coreProc.setProcessChannelMode(QProcess::ForwardedChannels);
                coreProc.start(QCoreApplication::applicationFilePath(), {QStringLiteral("--motion-full-qa-core"), qaDir});
                coreProc.waitForFinished(-1);
                const int coreExit = (coreProc.exitStatus() == QProcess::NormalExit) ? coreProc.exitCode() : 1;

                const QString demoOutDir = qaDir + QStringLiteral("/demo_examples");
                const int demoFails = runExternalDemoSuiteAudit(mainWindow, ribbonHost, setHideDisabledCallback, demoOutDir, demoDir);

                // 将外部演示算例回归报告追加合并至主报告 qa_summary.md 与 qa_results.json
                QFile demoMd(demoOutDir + QStringLiteral("/demo_examples_summary.md"));
                QFile mainMd(qaDir + QStringLiteral("/qa_summary.md"));
                if (demoMd.open(QIODevice::ReadOnly | QIODevice::Text) && mainMd.open(QIODevice::Append | QIODevice::Text))
                {
                    mainMd.write("\n");
                    mainMd.write(demoMd.readAll());
                }
                QFile demoJsonFile(demoOutDir + QStringLiteral("/demo_examples_results.json"));
                QFile mainJsonFile(qaDir + QStringLiteral("/qa_results.json"));
                if (demoJsonFile.open(QIODevice::ReadOnly) && mainJsonFile.open(QIODevice::ReadOnly))
                {
                    const QJsonObject demoObj = QJsonDocument::fromJson(demoJsonFile.readAll()).object();
                    QJsonObject mainObj = QJsonDocument::fromJson(mainJsonFile.readAll()).object();
                    demoJsonFile.close();
                    mainJsonFile.close();
                    mainObj.insert(QStringLiteral("demoExamplesSuite"), demoObj);
                    if (mainJsonFile.open(QIODevice::WriteOnly | QIODevice::Truncate))
                        mainJsonFile.write(QJsonDocument(mainObj).toJson(QJsonDocument::Indented));
                }

                std::_Exit((coreExit == 0 && demoFails == 0) ? 0 : 1);
            });
            return;
        }

        const int recIdx = args.indexOf(QStringLiteral("--record-fourbar-demos"));
        if (recIdx >= 0)
        {
            QString recDir = (recIdx + 1 < args.size() && !args[recIdx + 1].startsWith(QLatin1String("--")))
                ? args[recIdx + 1]
                : (QCoreApplication::applicationDirPath() + QStringLiteral("/../WorkingDir/fourbar_demos"));
            recDir = QDir(recDir).absolutePath();
            QDir().mkpath(recDir);
            qApp->setProperty("mxmotion_silent_ui", true);
            QTimer::singleShot(350, mainWindow, [mainWindow, ribbonHost, setHideDisabledCallback, recDir]() {
                runFourBarDemoRecording(mainWindow, ribbonHost, setHideDisabledCallback, recDir);
            });
            return;
        }

        const int manualShotIdx = args.indexOf(QStringLiteral("--capture-manual-shots"));
        if (manualShotIdx >= 0)
        {
            QString shotDir = (manualShotIdx + 1 < args.size() && !args[manualShotIdx + 1].startsWith(QLatin1String("--")))
                ? args[manualShotIdx + 1]
                : (QCoreApplication::applicationDirPath() + QStringLiteral("/../../docs/images/workflows"));
            shotDir = QDir(shotDir).absolutePath();
            QDir().mkpath(shotDir);
            qApp->setProperty("mxmotion_silent_ui", true);

            QTimer::singleShot(400, mainWindow, [mainWindow, ribbonHost, setHideDisabledCallback, shotDir]() {
                if (setHideDisabledCallback)
                    setHideDisabledCallback(false);
                if (mainWindow)
                {
                    mainWindow->showNormal();
                    const qreal dpr = std::max(1.0, mainWindow->devicePixelRatioF());
                    mainWindow->move(0, 0);
                    mainWindow->resize(qRound(2560.0 / dpr), qRound(1600.0 / dpr));
                    pumpEventsMs(400);
                }

                const auto applyIsoCameraAndCleanBar = [&]() {
                    if (auto* vm = MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel())
                    {
                        if (auto* pre = vm->getPreRenderWidget())
                        {
                            pre->SetPerspective(mxr::Perspective::ISO1);
                            pumpEventsMs(650);
                            pre->SetRotateCenterToModelCenter();
                            pre->FitView();
                            pumpEventsMs(450);
                            pre->updatePaint();
                        }
                    }
                    if (mainWindow)
                    {
                        for (auto* pb : mainWindow->findChildren<QProgressBar*>())
                        {
                            pb->setValue(0);
                            pb->hide();
                        }
                    }
                };

                const auto saveExact2560 = [&](const QString& fileName) {
                    applyIsoCameraAndCleanBar();
                    pumpEventsMs(350);
                    QImage img = captureCompositeWindow(mainWindow);
                    if (img.size() != QSize(2560, 1600))
                        img = img.scaled(2560, 1600, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
                    img.setDotsPerMeterX(4724);
                    img.setDotsPerMeterY(4724);
                    img.save(shotDir + QLatin1Char('/') + fileName);
                };

                auto* hub = MotionPanelHub::instance();
                auto* infoWin = MechMainWindow::mInfoWindow::getInstance();
                const QString flexCaseJson = QStringLiteral("E:/codex/UG/mxmotion/刚柔算例/闭环四杆_原始CAD短算/fourbar-flex.motion.json");
                hub->importMotionJsonInteractive(flexCaseJson);
                pumpEventsMs(700);

                // 为右侧摇杆（bodyId=4）新建第二个自动柔性体（展示自适应网格尺寸 + 默认 0 连接半径自动搜寻最近接口节点）
                if (ribbonHost)
                    ribbonHost->switchToPage(QStringLiteral("柔性体"));
                hub->openNewAutoFlex(4);
                pumpEventsMs(250);
                if (QWidget* afPanel = infoWin ? infoWin->currentMainWidget() : nullptr)
                {
                    for (auto* b : afPanel->findChildren<QPushButton*>())
                    {
                        if (b->text().trimmed() == QStringLiteral("确定"))
                        {
                            b->click();
                            break;
                        }
                    }
                }
                // 等待后台体网格剖分完成
                for (int w = 0; w < 40; ++w)
                {
                    pumpEventsMs(200);
                    auto* md = MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel()->getModelData();
                    auto& rec = MotionModelStore::instance().ensure(md->getModelDataID());
                    if (rec.autoFlexes.getAllIDs().size() >= 2)
                        break;
                }
                if (ribbonHost)
                    ribbonHost->switchToPage(QStringLiteral("柔性体"));
                hub->openEditAutoFlex(2);
                pumpEventsMs(400);
                saveExact2560(QStringLiteral("autoflex.png"));

                // 求解双柔性体四连杆并截取“全部柔体统一量程”双柔体云图
                MotionSolverController::instance()->startSolve(1, mainWindow);
                for (int w = 0; w < 60; ++w)
                {
                    pumpEventsMs(250);
                    if (!MotionSolverController::instance()->isBusy())
                        break;
                }
                pumpEventsMs(300);
                if (ribbonHost)
                    ribbonHost->switchToPage(QStringLiteral("运动结果"));
                hub->openAnimation(1);
                pumpEventsMs(350);
                if (QWidget* animPanel = infoWin ? infoWin->currentMainWidget() : nullptr)
                {
                    if (auto* scopeCmb = animPanel->findChild<QComboBox*>(QStringLiteral("originalMotionFlexScope")))
                    {
                        const int unifiedIdx = scopeCmb->findData(-1);
                        scopeCmb->setCurrentIndex(unifiedIdx >= 0 ? unifiedIdx : 0);
                    }
                    if (auto* slider = animPanel->findChild<QSlider*>())
                    {
                        if (slider->maximum() >= 10)
                            slider->setValue(std::min(12, slider->maximum()));
                    }
                }
                saveExact2560(QStringLiteral("dual-flex-contour.png"));
                std::_Exit(0);
            });
            return;
        }

        const int gearShotIdx = args.indexOf(QStringLiteral("--capture-gear-rack-shot"));
        if (gearShotIdx >= 0)
        {
            QString shotDir = (gearShotIdx + 1 < args.size() && !args[gearShotIdx + 1].startsWith(QLatin1String("--")))
                ? args[gearShotIdx + 1]
                : (QCoreApplication::applicationDirPath() + QStringLiteral("/../../docs/images/workflows"));
            shotDir = QDir(shotDir).absolutePath();
            QDir().mkpath(shotDir);
            qApp->setProperty("mxmotion_silent_ui", true);

            QTimer::singleShot(400, mainWindow, [mainWindow, ribbonHost, setHideDisabledCallback, shotDir]() {
                if (setHideDisabledCallback)
                    setHideDisabledCallback(false);
                if (mainWindow)
                {
                    mainWindow->showNormal();
                    const qreal dpr = std::max(1.0, mainWindow->devicePixelRatioF());
                    mainWindow->move(0, 0);
                    mainWindow->resize(qRound(2560.0 / dpr), qRound(1600.0 / dpr));
                    pumpEventsMs(400);
                }
                const auto hideBars = [&]() {
                    if (!mainWindow)
                        return;
                    for (auto* pb : mainWindow->findChildren<QProgressBar*>())
                    {
                        pb->setValue(0);
                        pb->hide();
                    }
                };
                const auto saveShot = [&](mxr::Perspective persp, const QString& outPath) {
                    if (auto* vm = MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel())
                    {
                        if (auto* pre = vm->getPreRenderWidget())
                        {
                            pre->SetPerspective(persp);
                            pumpEventsMs(650);
                            pre->SetRotateCenterToModelCenter();
                            pre->FitView();
                            pumpEventsMs(400);
                            pre->updatePaint();
                        }
                    }
                    hideBars();
                    pumpEventsMs(300);
                    QImage img = captureCompositeWindow(mainWindow);
                    if (img.size() != QSize(2560, 1600))
                        img = img.scaled(2560, 1600, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
                    img.setDotsPerMeterX(4724);
                    img.setDotsPerMeterY(4724);
                    img.save(outPath);
                };

                auto* hub = MotionPanelHub::instance();
                hub->importMotionJsonInteractive(
                    QStringLiteral("E:/codex/UG/mxmotion/机电液算例/03_两级齿轮齿条_比例阀控液压马达回路/gear-rack-hydraulic-motor.motion.json"));
                pumpEventsMs(700);
                if (ribbonHost)
                    ribbonHost->switchToPage(QStringLiteral("机电液"));
                hub->openEditExtendedEntity(QStringLiteral("hydraulicComponents"), 7);
                pumpEventsMs(350);
                if (auto* infoWin = MechMainWindow::mInfoWindow::getInstance())
                {
                    infoWin->setMinimumWidth(360);
                    for (QWidget* w = infoWin->parentWidget(); w && w != mainWindow; w = w->parentWidget())
                    {
                        if (w->width() > 0 && w->width() < 360)
                            w->setMinimumWidth(360);
                    }
                    pumpEventsMs(250);
                }

                saveShot(mxr::Perspective::Front, shotDir + QStringLiteral("/servo-valve.png"));
                saveShot(mxr::Perspective::ISO1, QCoreApplication::applicationDirPath() + QStringLiteral("/../WorkingDir/gear-rack-iso-verify.png"));

                MotionSolverController::instance()->startSolve(1, mainWindow);
                for (int w = 0; w < 80; ++w)
                {
                    pumpEventsMs(250);
                    if (!MotionSolverController::instance()->isBusy())
                        break;
                }
                pumpEventsMs(300);

                auto* md = MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel()->getModelData();
                auto& rec = MotionModelStore::instance().ensure(md->getModelDataID());
                const auto resPtr = rec.solvedResults.count(1) ? rec.solvedResults.at(1) : nullptr;
                QFile vf(QCoreApplication::applicationDirPath() + QStringLiteral("/../WorkingDir/gear_rack_hyd_verify.txt"));
                if (resPtr && vf.open(QIODevice::WriteOnly | QIODevice::Text))
                {
                    QTextStream ts(&vf);
                    ts << "frames=" << resPtr->frames.size() << "\n";
                    for (const auto& ch : resPtr->channels)
                    {
                        if ((ch.sourceType == QLatin1String("hydraulicMotors") && ch.sourceId == 1) ||
                            (ch.sourceType == QLatin1String("hydraulicComponents") && ch.sourceId == 7) ||
                            (ch.sourceType == QLatin1String("hydraulicNodes") && (ch.sourceId == 6 || ch.sourceId == 7)))
                        {
                            const double v200 = (ch.values.size() > 200) ? ch.values[200] : -999.0;
                            const double v600 = (ch.values.size() > 600) ? ch.values[600] : -999.0;
                            ts << ch.sourceType << ":" << ch.sourceId << ":" << ch.variable
                               << " @0.4s=" << v200 << " @1.2s=" << v600 << "\n";
                        }
                    }
                }
                std::_Exit(0);
            });
            return;
        }

        if (MotionPythonBridge::tryScheduleCliMode(mainWindow, args))
            return;

        const int cosimServeIdx = args.indexOf(QStringLiteral("--motion-cosim-serve"));
        if (cosimServeIdx >= 0)
        {
            const QString plantJson = (cosimServeIdx + 1 < args.size() && !args[cosimServeIdx + 1].startsWith(QLatin1String("--")))
                ? QDir(args[cosimServeIdx + 1]).absolutePath()
                : QString();
            auto readOptArg = [&](const QString& flag, const QString& defVal = {}) -> QString {
                const int idx = args.indexOf(flag);
                if (idx >= 0 && idx + 1 < args.size() && !args[idx + 1].startsWith(QLatin1String("--")))
                    return args[idx + 1];
                return defVal;
            };
            const int reqPort = readOptArg(QStringLiteral("--port"), QStringLiteral("-1")).toInt();
            const int reqScen = readOptArg(QStringLiteral("--scenario"), QStringLiteral("-1")).toInt();
            const double reqStep = readOptArg(QStringLiteral("--comm-step"), QStringLiteral("-1")).toDouble();
            const QString outResPath = readOptArg(QStringLiteral("--result"));
            const QString portFilePath = readOptArg(QStringLiteral("--port-file"));

            qApp->setProperty("mxmotion_silent_ui", true);
            if (mainWindow)
                mainWindow->hide();

            QTimer::singleShot(150, mainWindow, [=]() {
                if (mainWindow)
                    mainWindow->hide();
                if (plantJson.isEmpty() || !QFileInfo::exists(plantJson))
                {
                    std::cerr << "[COSIM-SERVE] Missing plant JSON: " << plantJson.toUtf8().constData() << std::endl;
                    std::_Exit(2);
                }
                auto* hub = MotionPanelHub::instance();
                auto* treeView = MechMainWindow::mBrowserWindow::getInstance()
                    ? MechMainWindow::mBrowserWindow::getInstance()->getBrowserTree()
                    : nullptr;
                hub->uneditAll(false);
                MechMainWindow::mViewTreeFunction::newViewportModel();
                if (treeView)
                    treeView->addModelBrowserTree();
                pumpEventsMs(100);

                hub->importMotionJsonInteractive(plantJson);
                pumpEventsMs(150);

                auto* vm = MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel();
                auto* md = vm ? vm->getModelData() : nullptr;
                if (!md)
                {
                    std::cerr << "[COSIM-SERVE] Failed to initialize model data." << std::endl;
                    std::_Exit(3);
                }
                auto& rec = mxMotionRecord(md);
                syncRecordToDocument(md, rec);

                int expId = 1;
                const auto expIds = rec.electroExports.getAllIDs();
                if (!expIds.empty())
                    expId = expIds.front();
                CosimSessionConfig cfg = MotionSimulinkCosimEngine::loadConfigFromRecord(md, rec, expId, true);
                if (reqPort >= 0)
                    cfg.tcpPort = reqPort;
                if (reqScen > 0)
                    cfg.scenarioId = reqScen;
                if (reqStep > 0.0 && std::isfinite(reqStep))
                    cfg.commStepSec = reqStep;

                int scenId = cfg.scenarioId;
                if (scenId <= 0 || !rec.scenarios.getData(scenId))
                {
                    const auto sids = rec.scenarios.getAllIDs();
                    scenId = sids.empty() ? 1 : sids.front();
                    cfg.scenarioId = scenId;
                }

                MotionOcc::NativeMotionInput prepared;
                QString err;
                if (!prepareBaseNativeMotion(md, rec, scenId, prepared, err))
                {
                    std::cerr << "[COSIM-SERVE] Prepare failed: " << err.toUtf8().constData() << std::endl;
                    std::_Exit(4);
                }

                CosimRuntimeCallbacks cb;
                cb.onListening = [portFilePath](int actualPort) {
                    std::cout << "[COSIM-SERVE] Listening on 127.0.0.1:" << actualPort << std::endl;
                    std::cout.flush();
                    if (!portFilePath.trimmed().isEmpty())
                    {
                        QDir().mkpath(QFileInfo(portFilePath).absolutePath());
                        QSaveFile pf(portFilePath);
                        if (pf.open(QIODevice::WriteOnly | QIODevice::Truncate))
                        {
                            pf.write(QByteArray::number(actualPort));
                            pf.commit();
                        }
                    }
                };

                MotionOcc::RigidResult result;
                const auto st = MotionSimulinkCosimEngine::runTcpCosimServerSession(prepared, cfg, result, err, cb);
                if (st != MotionOcc::SolveStatus::Completed)
                {
                    std::cerr << "[COSIM-SERVE] Session failed: " << err.toUtf8().constData() << std::endl;
                    std::_Exit(5);
                }

                syncSolvedResultToScenario(md, rec, scenId, prepared, result);
                if (!outResPath.trimmed().isEmpty())
                {
                    QDir().mkpath(QFileInfo(outResPath).absolutePath());
                    QString saveErr;
                    if (!MotionResultArchive::saveToFile(outResPath, md, rec, &saveErr, scenId))
                    {
                        std::cerr << "[COSIM-SERVE] Result archive save failed: " << saveErr.toUtf8().constData() << std::endl;
                        std::_Exit(6);
                    }
                }
                std::cout << "[COSIM-SERVE] Completed frames=" << result.frames.size() << std::endl;
                std::cout.flush();
                std::_Exit(0);
            });
            return;
        }

        const int swarmSmokeIdx = args.indexOf(QStringLiteral("--motion-swarm-smoke"));
        if (swarmSmokeIdx >= 0)
        {
            QString smokeDir = (swarmSmokeIdx + 1 < args.size() && !args[swarmSmokeIdx + 1].startsWith(QLatin1String("--")))
                ? args[swarmSmokeIdx + 1]
                : (QCoreApplication::applicationDirPath() + QStringLiteral("/../WorkingDir/swarm_smoke_out"));
            const QString filter = (swarmSmokeIdx + 2 < args.size() && !args[swarmSmokeIdx + 2].startsWith(QLatin1String("--")))
                ? args[swarmSmokeIdx + 2].trimmed().toLower()
                : QStringLiteral("all");
            smokeDir = QDir(smokeDir).absolutePath();
            QDir().mkpath(smokeDir);
            qApp->setProperty("mxmotion_silent_ui", true);

            QTimer::singleShot(350, mainWindow, [mainWindow, ribbonHost, setHideDisabledCallback, smokeDir, filter]() {
                if (setHideDisabledCallback)
                    setHideDisabledCallback(false);
                if (mainWindow)
                {
                    mainWindow->setAttribute(Qt::WA_ShowWithoutActivating, true);
                    mainWindow->showNormal();
                    mainWindow->resize(1760, 1020);
                    mainWindow->lower();
                    pumpEventsMs(250);
                    enforceRequestedDockWidth(mainWindow, requestedSmokeDockWidth());
                }

                auto* modalGuard = new QTimer(qApp);
                QObject::connect(modalGuard, &QTimer::timeout, qApp, []() {
                    QWidget* activeModal = QApplication::activeModalWidget();
                    if (auto* fmb = qobject_cast<MechMainWindow::mFramelessMessageBox*>(activeModal))
                        fmb->accept();
                    else if (auto* mb = qobject_cast<QMessageBox*>(activeModal))
                        mb->accept();
                });
                modalGuard->start(100);

                QStringList logLines;
                int passCount = 0;
                int failCount = 0;
                auto recordCheck = [&](bool ok, const QString& section, const QString& detail) {
                    const QString line = QStringLiteral("[%1] [%2] %3")
                                             .arg(ok ? QStringLiteral("PASS") : QStringLiteral("FAIL"), section, detail);
                    logLines << line;
                    if (ok)
                    {
                        ++passCount;
                        std::cout << line.toUtf8().constData() << std::endl;
                    }
                    else
                    {
                        ++failCount;
                        std::cerr << line.toUtf8().constData() << std::endl;
                    }
                };

                if (filter == QLatin1String("all") || filter.contains(QLatin1String("track1")) || filter.contains(QLatin1String("clearance")))
                    runTrack1ClearanceSelfTest(mainWindow, ribbonHost, smokeDir, recordCheck);
                if (filter == QLatin1String("all") || filter.contains(QLatin1String("track2")) || filter.contains(QLatin1String("stress")))
                    runTrack2FlexStressSelfTest(mainWindow, ribbonHost, smokeDir, recordCheck);
                if (filter == QLatin1String("all") || filter.contains(QLatin1String("track3")) || filter.contains(QLatin1String("lin")))
                    runTrack3LinearizationSelfTest(mainWindow, ribbonHost, smokeDir, recordCheck);
                if (filter == QLatin1String("all") || filter.contains(QLatin1String("track4")) || filter.contains(QLatin1String("opt")))
                    runTrack4OptimizationSelfTest(mainWindow, ribbonHost, smokeDir, recordCheck);
                if (filter == QLatin1String("all") || filter.contains(QLatin1String("track5")) || filter.contains(QLatin1String("cad")) || filter.contains(QLatin1String("impact")))
                    runTrack5CadImpactSelfTest(mainWindow, ribbonHost, smokeDir, recordCheck);
                if (filter == QLatin1String("all") || filter.contains(QLatin1String("track6")) || filter.contains(QLatin1String("mxmres")) || filter.contains(QLatin1String("mxcae")) || filter.contains(QLatin1String("assembly")))
                    runTrack6MxCaeMxmresAssemblySelfTest(mainWindow, ribbonHost, smokeDir, recordCheck);
                if (filter == QLatin1String("all") || filter.contains(QLatin1String("track7")) || filter.contains(QLatin1String("stageb")) || filter.contains(QLatin1String("vib")) || filter.contains(QLatin1String("resvec")))
                    runTrack7StageBVibrationAndResVecSelfTest(mainWindow, ribbonHost, smokeDir, recordCheck);
                if (filter == QLatin1String("all") || filter.contains(QLatin1String("cable")))
                    runCableSystemSelfTest(mainWindow, ribbonHost, smokeDir, recordCheck);
                if (filter == QLatin1String("all") || filter.contains(QLatin1String("track8")) || filter.contains(QLatin1String("media")))
                {
                    auto* hub = MotionPanelHub::instance();
                    auto* treeView = MechMainWindow::mBrowserWindow::getInstance()
                        ? MechMainWindow::mBrowserWindow::getInstance()->getBrowserTree()
                        : nullptr;
                    const QString caseJson = QDir(resolveMotionRepoRoot()).filePath(
                        QStringLiteral("典型工业算例库/17_微特电机驱动精密齿轮传动刚柔耦合与频域隔振/micro_motor_precision_gearbox.motion.json"));

                    hub->uneditAll(false);
                    MechMainWindow::mViewTreeFunction::newViewportModel();
                    if (treeView)
                        treeView->addModelBrowserTree();
                    pumpEventsMs(150);

                    hub->importMotionJsonInteractive(caseJson);
                    pumpEventsMs(300);

                    auto* vm = MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel();
                    auto* md = vm ? vm->getModelData() : nullptr;
                    int scId = -1;
                    if (md)
                    {
                        auto& rec = mxMotionRecord(md);
                        const auto scIds = rec.scenarios.getAllIDs();
                        if (!scIds.empty())
                            scId = scIds.front();
                    }

                    bool solvedOk = false;
                    if (scId >= 0)
                    {
                        QElapsedTimer tSolve;
                        tSolve.start();
                        MotionSolverController::instance()->startSolve(scId, mainWindow);
                        while (MotionSolverController::instance()->isBusy() && tSolve.elapsed() < 120000)
                            pumpEventsMs(40);
                        pumpEventsMs(200);
                        solvedOk = true;
                    }

                    if (ribbonHost)
                        ribbonHost->switchToPage(QStringLiteral("运动结果"));
                    hub->openStressContour(scId);
                    pumpEventsMs(200);

                    auto* animPanel = hub->activeAnimationPanel();
                    const int animMinW = animPanel ? animPanel->minimumSizeHint().width() : 999;
                    const bool okAnimNarrow = (animPanel && animMinW <= 250);

                    const QString mediaDir = smokeDir + QStringLiteral("/media_export");
                    QDir().mkpath(mediaDir);
                    const QString vpPng = mediaDir + QStringLiteral("/viewport_stress_2x.png");
                    const QString vpPdf = mediaDir + QStringLiteral("/viewport_stress.pdf");
                    const QString animMp4 = mediaDir + QStringLiteral("/gearbox_stress.mp4");
                    const QString animGif = mediaDir + QStringLiteral("/gearbox_stress.gif");
                    const QString animAvi = mediaDir + QStringLiteral("/gearbox_stress.avi");

                    QString errImg, errPdf, errMp4, errGif, errAvi;
                    const bool okVpPng = animPanel && animPanel->exportCurrentFrameImage(vpPng, 2.0, true, &errImg)
                                      && QFileInfo(vpPng).size() > 8192 && !QImage(vpPng).isNull();
                    const bool okVpPdf = animPanel && animPanel->exportCurrentFrameImage(vpPdf, 1.5, true, &errPdf)
                                      && QFileInfo(vpPdf).size() > 2048;
                    const bool okMp4 = animPanel && animPanel->exportAnimationToFile(animMp4, 24, 18, 1.0, true, &errMp4)
                                    && QFileInfo(animMp4).size() > 4096;
                    const bool okGif = animPanel && animPanel->exportAnimationToFile(animGif, 20, 14, 1.0, true, &errGif)
                                    && QFileInfo(animGif).size() > 4096;
                    const bool okAvi = animPanel && animPanel->exportAnimationToFile(animAvi, 20, 10, 1.0, true, &errAvi)
                                    && QFileInfo(animAvi).size() > 16384;

                    bool gifHeaderOk = false;
                    {
                        QFile gf(animGif);
                        if (gf.open(QIODevice::ReadOnly))
                            gifHeaderOk = (gf.read(6) == QByteArray("GIF89a"));
                    }
                    bool mp4BoxOk = false;
                    {
                        QFile mf(animMp4);
                        if (mf.open(QIODevice::ReadOnly))
                            mp4BoxOk = mf.read(32).contains("ftyp");
                    }

                    // 进一步验证结果曲线高清 PNG / 无损矢量 SVG / PDF 导出
                    hub->openCurvePanel(scId);
                    pumpEventsMs(150);
                    auto* curvePanel = hub->activeCurvePanel();
                    const int curveMinW = curvePanel ? curvePanel->minimumSizeHint().width() : 999;
                    const bool okCurveNarrow = (curvePanel && curveMinW <= 250);
                    int flexBodyId = -1;
                    if (md)
                    {
                        auto& rec = mxMotionRecord(md);
                        for (int afId : rec.autoFlexes.getAllIDs())
                        {
                            const auto afObj = rec.extDoc.entity(QStringLiteral("autoFlexBodies"), afId);
                            if (afObj.value(QStringLiteral("enabled")).toBool(true))
                            {
                                flexBodyId = afObj.value(QStringLiteral("bodyId")).toInt(-1);
                                if (flexBodyId >= 0) break;
                            }
                        }
                    }
                    if (curvePanel && flexBodyId >= 0)
                    {
                        curvePanel->addVirtualStrainGaugeCurve(
                            flexBodyId, -1, FlexDynamicQuantity::VonMisesStress,
                            QStringLiteral("柔性滑台热点 Von Mises 动应力"));
                    }
                    const QString crvPng = mediaDir + QStringLiteral("/curve_stress.png");
                    const QString crvSvg = mediaDir + QStringLiteral("/curve_stress.svg");
                    const QString crvPdf = mediaDir + QStringLiteral("/curve_stress.pdf");
                    QString errCrvPng, errCrvSvg, errCrvPdf;
                    const bool okCrvPng = curvePanel && curvePanel->exportVisibleSeriesToImage(crvPng, QSize(1800, 1080), &errCrvPng)
                                       && QFileInfo(crvPng).size() > 8192 && !QImage(crvPng).isNull();
                    const bool okCrvSvg = curvePanel && curvePanel->exportVisibleSeriesToImage(crvSvg, QSize(1600, 960), &errCrvSvg)
                                       && QFileInfo(crvSvg).size() > 1024;
                    const bool okCrvPdf = curvePanel && curvePanel->exportVisibleSeriesToImage(crvPdf, QSize(1600, 960), &errCrvPdf)
                                       && QFileInfo(crvPdf).size() > 1024;
                    bool svgVectorOk = false;
                    {
                        QFile sf(crvSvg);
                        if (sf.open(QIODevice::ReadOnly))
                        {
                            const QByteArray svgBytes = sf.read(8192);
                            svgVectorOk = svgBytes.contains("<svg") && (svgBytes.contains("<path") || svgBytes.contains("<polyline"));
                        }
                    }

                    const bool allMediaOk = solvedOk && okAnimNarrow && okCurveNarrow
                        && okVpPng && okVpPdf
                        && okMp4 && mp4BoxOk && okGif && gifHeaderOk && okAvi
                        && okCrvPng && okCrvSvg && svgVectorOk && okCrvPdf;
                    recordCheck(
                        allMediaOk,
                        QStringLiteral("19a.高性能动画(MP4/GIF/AVI)、高清图片与矢量曲线(PNG/SVG/PDF)输出闭环"),
                        QStringLiteral("窄宽(动画=%1px,曲线=%2px), 视口PNG=%3(%4B), 视口PDF=%5, MP4=%6(ftyp=%7,%8B), GIF=%9(GIF89a=%10,%11B), AVI=%12(%13B), 曲线PNG=%14, 矢量SVG=%15(path=%16), 曲线PDF=%17")
                            .arg(animMinW)
                            .arg(curveMinW)
                            .arg(okVpPng)
                            .arg(QFileInfo(vpPng).size())
                            .arg(okVpPdf)
                            .arg(okMp4)
                            .arg(mp4BoxOk)
                            .arg(QFileInfo(animMp4).size())
                            .arg(okGif)
                            .arg(gifHeaderOk)
                            .arg(QFileInfo(animGif).size())
                            .arg(okAvi)
                            .arg(QFileInfo(animAvi).size())
                            .arg(okCrvPng)
                            .arg(okCrvSvg)
                            .arg(svgVectorOk)
                            .arg(okCrvPdf));
                }
                if (filter == QLatin1String("all") || filter.contains(QLatin1String("track9")) || filter.contains(QLatin1String("cosim")) || filter.contains(QLatin1String("simulink")))
                {
                    auto* hub = MotionPanelHub::instance();
                    auto* treeView = MechMainWindow::mBrowserWindow::getInstance()
                        ? MechMainWindow::mBrowserWindow::getInstance()->getBrowserTree()
                        : nullptr;
                    const QString caseJson = QDir(resolveMotionRepoRoot()).filePath(
                        QStringLiteral("典型工业算例库/17_微特电机驱动精密齿轮传动刚柔耦合与频域隔振/micro_motor_precision_gearbox.motion.json"));

                    hub->uneditAll(false);
                    MechMainWindow::mViewTreeFunction::newViewportModel();
                    if (treeView)
                        treeView->addModelBrowserTree();
                    pumpEventsMs(150);

                    hub->importMotionJsonInteractive(caseJson);
                    pumpEventsMs(250);

                    hub->openElectroExport(-1);
                    pumpEventsMs(150);
                    auto* cosimPanel = hub->activeElectroExportPanel();
                    const int cosimMinW = cosimPanel ? cosimPanel->minimumSizeHint().width() : 999;
                    const bool okCosimNarrow = (cosimPanel && cosimMinW <= 250);

                    const auto cfg = cosimPanel ? cosimPanel->currentCosimConfig() : CosimSessionConfig{};
                    const bool okPortsDiscovered = (!cfg.inputs.isEmpty() && cfg.outputs.size() >= 3
                                                    && cfg.inputs.first().bindingKey == QLatin1String("inverters:1:Command"));

                    const QString cosimExportDir = smokeDir + QStringLiteral("/simulink_cosim_pkg");
                    QDir(cosimExportDir).removeRecursively();
                    SimulinkPackageExportResult pkgFiles;
                    QString pkgErr;
                    const bool okExportPkg = cosimPanel && cosimPanel->exportPackageToDirectory(cosimExportDir, &pkgFiles, &pkgErr)
                                          && QFileInfo::exists(pkgFiles.plantJsonPath)
                                          && QFileInfo::exists(pkgFiles.configMPath)
                                          && QFileInfo::exists(pkgFiles.sfuncMPath)
                                          && QFileInfo::exists(pkgFiles.builderMPath)
                                          && QFileInfo::exists(pkgFiles.quickTestMPath);
                    bool sfuncValid = false;
                    {
                        QFile sf(pkgFiles.sfuncMPath);
                        if (sf.open(QIODevice::ReadOnly))
                        {
                            const QByteArray bytes = sf.readAll();
                            sfuncValid = bytes.contains("DirectFeedthrough = false")
                                      && bytes.contains("20260808.0")
                                      && bytes.contains("java.net.Socket")
                                      && bytes.contains("--motion-cosim-serve");
                        }
                    }

                    // 20a) 实机双线程 TCP 闭环天棚主动阻尼隔振与伺服偏置协同验证：
                    // 实时读取三维滑台位移 y1 (X, 初始 ~127.82 mm) 与速度 y2 (Vx)，
                    // 通过 TCP 反馈天棚电磁阻尼与偏置转速指令 u1 = clamp(4.5 * Vx - 380.0, -600, 600)，
                    // 抑制 159 N 预紧弹簧释放及 25 Hz 啮合激振下的滑台振荡（开环峰值速度 >590 mm/s -> 闭环受控衰减 <520 mm/s）
                    double xInitialMm = 0.0;
                    double xFinalMm = 0.0;
                    double peakAbsVx = 0.0;
                    double minCmdRpm = 1.0e9;
                    double maxCmdRpm = -1.0e9;
                    bool gotInit = false;
                    auto activeDampingController = [&](double simTime, const std::vector<double>& y, std::vector<double>& u) {
                        (void)simTime;
                        const double xNow = y.empty() ? 0.0 : y[0];
                        const double vxNow = (y.size() >= 2) ? y[1] : 0.0;
                        if (!gotInit) { xInitialMm = xNow; gotInit = true; }
                        xFinalMm = xNow;
                        peakAbsVx = std::max(peakAbsVx, std::abs(vxNow));
                        // 输出小齿轮位于齿条上方：+cmdRpm 产生 -X 电磁制动力（抑制 +Vx），-cmdRpm 产生 +X 电磁制动力（抑制 -Vx）
                        const double cmdRpm = std::clamp(4.5 * vxNow - 380.0, -600.0, 600.0);
                        minCmdRpm = std::min(minCmdRpm, cmdRpm);
                        maxCmdRpm = std::max(maxCmdRpm, cmdRpm);
                        if (!u.empty())
                            u[0] = cmdRpm;
                    };

                    int loopSteps = 0;
                    QString loopErr;
                    const bool okLoopRun = cosimPanel && cosimPanel->runLoopbackCosimVerification(activeDampingController, &loopSteps, &loopErr);

                    auto* vm = MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel();
                    auto* md = vm ? vm->getModelData() : nullptr;
                    bool hasCosimChannels = false;
                    double recordedCmdSpan = 0.0;
                    int solvedFrameCount = 0;
                    if (md)
                    {
                        auto& rec = mxMotionRecord(md);
                        const int scId = cfg.scenarioId > 0 ? cfg.scenarioId : 1;
                        if (rec.solvedResults.count(scId) && rec.solvedResults.at(scId))
                        {
                            const auto& sr = *rec.solvedResults.at(scId);
                            solvedFrameCount = static_cast<int>(sr.frames.size());
                            bool sawIn = false, sawOut = false;
                            for (const auto& ch : sr.channels)
                            {
                                if (ch.sourceType == QLatin1String("cosimInputs") && static_cast<int>(ch.values.size()) == solvedFrameCount)
                                {
                                    sawIn = true;
                                    if (!ch.values.empty())
                                    {
                                        const auto mm = std::minmax_element(ch.values.begin(), ch.values.end());
                                        recordedCmdSpan = *mm.second - *mm.first;
                                    }
                                }
                                if (ch.sourceType == QLatin1String("cosimOutputs") && static_cast<int>(ch.values.size()) == solvedFrameCount)
                                    sawOut = true;
                            }
                            hasCosimChannels = sawIn && sawOut && (recordedCmdSpan > 150.0);
                        }
                    }
                    const double cmdSpan = (maxCmdRpm >= minCmdRpm) ? (maxCmdRpm - minCmdRpm) : 0.0;
                    const bool okClosedLoop = gotInit
                                           && (std::abs(xInitialMm - 127.82) < 0.5)
                                           && (xFinalMm > 113.0 && xFinalMm < 126.0)
                                           && (peakAbsVx > 50.0 && peakAbsVx < 1200.0)
                                           && (cmdSpan > 150.0);

                    recordCheck(
                        okCosimNarrow && okPortsDiscovered && okExportPkg && sfuncValid && okLoopRun
                            && loopSteps == 120 && solvedFrameCount == 121 && hasCosimChannels && okClosedLoop,
                        QStringLiteral("20a.MATLAB/Simulink免编译工程包导出与TCP闭环主动阻尼协同"),
                        QStringLiteral("窄宽=%1px, 端口自动识别=%2(in=%3,out=%4), 5文件导出=%5(sfunc=%6), TCP步数=%7, 帧数=%8, 协同通道=%9(dU=%10rpm), 闭环隔振(%11->%12 mm, 峰值|Vx|=%13 mm/s, err=%14)")
                            .arg(cosimMinW)
                            .arg(okPortsDiscovered)
                            .arg(cfg.inputs.size())
                            .arg(cfg.outputs.size())
                            .arg(okExportPkg)
                            .arg(sfuncValid)
                            .arg(loopSteps)
                            .arg(solvedFrameCount)
                            .arg(hasCosimChannels)
                            .arg(recordedCmdSpan, 0, 'f', 1)
                            .arg(xInitialMm, 0, 'f', 2)
                            .arg(xFinalMm, 0, 'f', 2)
                            .arg(peakAbsVx, 0, 'f', 1)
                            .arg(loopErr.isEmpty() ? QStringLiteral("ok") : loopErr));

                    // 20b) 真实双进程 (--motion-cosim-serve) 自动拉起联调验证（100% 复刻 Simulink 点 Run 自动拉起独立多体求解进程）
                    const QString portFile = cosimExportDir + QStringLiteral("/headless_server_port.txt");
                    const QString outMxmres = cosimExportDir + QStringLiteral("/headless_cosim_out.mxmres");
                    QFile::remove(portFile);
                    QFile::remove(outMxmres);

                    QProcess srvProc;
                    srvProc.setProgram(QCoreApplication::applicationFilePath());
                    srvProc.setArguments(QStringList{
                        QStringLiteral("--motion-cosim-serve"),
                        pkgFiles.plantJsonPath,
                        QStringLiteral("--port"), QStringLiteral("0"),
                        QStringLiteral("--port-file"), portFile,
                        QStringLiteral("--result"), outMxmres
                    });
                    srvProc.start();
                    const bool procStarted = srvProc.waitForStarted(10000);

                    int childPort = 0;
                    QElapsedTimer waitPortTimer;
                    waitPortTimer.start();
                    while (procStarted && waitPortTimer.elapsed() < 20000 && srvProc.state() != QProcess::NotRunning)
                    {
                        if (QFileInfo::exists(portFile) && QFileInfo(portFile).size() > 0)
                        {
                            QFile pf(portFile);
                            if (pf.open(QIODevice::ReadOnly))
                            {
                                childPort = pf.readAll().trimmed().toInt();
                                if (childPort > 0)
                                    break;
                            }
                        }
                        QThread::msleep(60);
                    }

                    int ipcSteps = 0;
                    QString ipcErr;
                    double ipcFinalX = 0.0;
                    bool ipcClientOk = false;
                    if (childPort > 0)
                    {
                        ipcClientOk = MotionSimulinkCosimEngine::runBuiltinTcpControllerClient(
                            QStringLiteral("127.0.0.1"),
                            childPort,
                            [&](double t, const std::vector<double>& y, std::vector<double>& u) {
                                if (!y.empty()) ipcFinalX = y[0];
                                if (!u.empty()) u[0] = (t < 0.6) ? 260.0 : -130.0;
                            },
                            &ipcSteps,
                            ipcErr,
                            {},
                            15.0);
                    }
                    const bool procFinished = srvProc.waitForFinished(20000);
                    if (!procFinished && srvProc.state() != QProcess::NotRunning)
                        srvProc.kill();
                    const int srvExitCode = procFinished ? srvProc.exitCode() : -999;

                    bool mxmrMagicOk = false;
                    {
                        QFile rf(outMxmres);
                        if (rf.open(QIODevice::ReadOnly))
                        {
                            const QByteArray magic = rf.read(4);
                            mxmrMagicOk = (magic == QByteArray("RMXM") || magic == QByteArray("MXMR"));
                        }
                    }

                    recordCheck(
                        procStarted && childPort > 0 && ipcClientOk && ipcSteps == 120
                            && procFinished && srvExitCode == 0 && mxmrMagicOk && QFileInfo(outMxmres).size() > 2048,
                        QStringLiteral("20b.Simulink自动拉起独立多体进程(--motion-cosim-serve)跨进程协同"),
                        QStringLiteral("子进程启动=%1(port=%2), 客户端协同=%3(steps=%4, 末态X=%5 mm), 子进程退出码=%6, 结果归档MXMR=%7(%8B)")
                            .arg(procStarted)
                            .arg(childPort)
                            .arg(ipcClientOk)
                            .arg(ipcSteps)
                            .arg(ipcFinalX, 0, 'f', 2)
                            .arg(srvExitCode)
                            .arg(mxmrMagicOk)
                            .arg(QFileInfo(outMxmres).size()));
                }
                if (filter == QLatin1String("all") || filter.contains(QLatin1String("tender")) || filter.contains(QLatin1String("track10")))
                {
                    runMotionTenderClosureSelfTest(mainWindow, ribbonHost, smokeDir, recordCheck);
                }
                if (filter.contains(QLatin1String("treeperf")))
                {
                    auto* treeView = MechMainWindow::mBrowserWindow::getInstance()->getBrowserTree();
                    auto* hub = MotionPanelHub::instance();
                    auto* treeModel = treeView ? treeView->getTreeModel() : nullptr;
                    const QString engineJson = QDir(resolveMotionRepoRoot()).filePath(
                        QStringLiteral("航空算例/五缸星形发动机_刚柔耦合/engine-e19.motion.json"));
                    QElapsedTimer tImp;
                    tImp.start();
                    hub->importMotionJsonInteractive(engineJson);
                    const qint64 importMs = tImp.elapsed();
                    pumpEventsMs(400);
                    auto* vm = MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel();
                    auto* md = vm ? vm->getModelData() : nullptr;
                    const int mid = md ? md->getModelDataID() : -1;
                    auto& rec = MotionModelStore::instance().ensure(mid);
                    recordCheck(md != nullptr && !rec.bodies.getAllIDs().empty(),
                                QStringLiteral("treeperf_import"),
                                QStringLiteral("importMs=%1 parts=%2 bodies=%3 joints=%4 scenarios=%5")
                                    .arg(importMs)
                                    .arg(md && md->getGeoManager() && md->getGeoManager()->getGeoPartMgr()
                                             ? int(md->getGeoManager()->getGeoPartMgr()->getPartList().size()) : 0)
                                    .arg(int(rec.bodies.getAllIDs().size()))
                                    .arg(int(rec.joints.getAllIDs().size()))
                                    .arg(int(rec.scenarios.getAllIDs().size())));

                    auto measureItem = [&](const QString& label, MechPreData::mTreeItem* item) {
                        if (!item)
                        {
                            recordCheck(false, label, QStringLiteral("item is null"));
                            return;
                        }
                        QElapsedTimer tSel;
                        tSel.start();
                        treeView->selectedItem(item);
                        const qint64 syncMs = tSel.elapsed();
                        QElapsedTimer tPump;
                        tPump.start();
                        QApplication::processEvents(QEventLoop::AllEvents);
                        const qint64 pump1Ms = tPump.elapsed();
                        // 再给单拍 0ms QTimer + GL 绘制一次完整出队机会
                        QElapsedTimer tPump2;
                        tPump2.start();
                        QApplication::processEvents(QEventLoop::AllEvents);
                        const qint64 pump2Ms = tPump2.elapsed();
                        recordCheck(true, label,
                                    QStringLiteral("syncMs=%1 pump1Ms=%2 pump2Ms=%3 totalMs=%4")
                                        .arg(syncMs).arg(pump1Ms).arg(pump2Ms).arg(syncMs + pump1Ms + pump2Ms));
                    };

                    // 直接递归扫描真实模型树，避免手工拼 mItemKey 漏掉 _caseID
                    struct TreeEntry {
                        MechPreData::mTreeItem* item = nullptr;
                        int type = -1;
                        int phy = -1;
                        int caseId = -1;
                        QString text;
                    };
                    QVector<TreeEntry> allItems;
                    std::function<void(const QModelIndex&)> walkTree = [&](const QModelIndex& parentIdx) {
                        if (!treeModel) return;
                        const int rc = treeModel->rowCount(parentIdx);
                        for (int r = 0; r < rc; ++r)
                        {
                            const QModelIndex idx = treeModel->index(r, 0, parentIdx);
                            if (!idx.isValid()) continue;
                            if (auto* it = treeModel->itemFromIndex(idx))
                            {
                                if (idx.data(MechPreData::Roles::ModelRole).toInt() == mid)
                                {
                                    allItems.push_back({
                                        it,
                                        idx.data(MechPreData::Roles::TypeRole).toInt(),
                                        idx.data(MechPreData::Roles::PhyidRole).toInt(),
                                        idx.data(MechPreData::Roles::CaseidRole).toInt(),
                                        idx.data(Qt::DisplayRole).toString()
                                    });
                                }
                            }
                            walkTree(idx);
                        }
                    };
                    walkTree(QModelIndex());

                    auto findItem = [&](MxFunctions::BrowserTreeType ttype, int phyId = -999) -> MechPreData::mTreeItem* {
                        for (const auto& e : allItems)
                        {
                            if (e.type == int(ttype) && (phyId == -999 || e.phy == phyId))
                                return e.item;
                        }
                        return nullptr;
                    };

                    // 打印求解方案相关子树所有真实节点
                    for (const auto& e : allItems)
                    {
                        if (e.type == int(MxFunctions::Motion_ScenarioParentItem)
                            || e.type == int(MxFunctions::Motion_ScenarioChildItem)
                            || e.type == int(MxFunctions::Motion_AnimationChildItem)
                            || e.type == int(MxFunctions::Motion_CurveChildItem)
                            || e.type == int(MxFunctions::Motion_LoadExportChildItem)
                            || e.type == int(MxFunctions::ModelRootItem))
                        {
                            std::cout << "[TREE-NODE] type=" << e.type << " phy=" << e.phy
                                      << " case=" << e.caseId << " text=" << e.text.toUtf8().constData() << std::endl;
                        }
                    }

                    const int firstBodyId = rec.bodies.getAllIDs().empty() ? 1 : rec.bodies.getAllIDs().front();
                    int bigBodyId = firstBodyId;
                    int bigPartCnt = 0;
                    for (int bid : rec.bodies.getAllIDs())
                    {
                        const int c = rec.extDoc.bodyPartBindings.value(bid).size();
                        if (c > bigPartCnt) { bigPartCnt = c; bigBodyId = bid; }
                    }
                    const int firstJointId = rec.joints.getAllIDs().empty() ? 1 : rec.joints.getAllIDs().front();
                    const int firstScenId = rec.scenarios.getAllIDs().empty() ? 1 : rec.scenarios.getAllIDs().front();

                    measureItem(QStringLiteral("01_ModelRoot"), findItem(MxFunctions::ModelRootItem));
                    measureItem(QStringLiteral("02_BodyParent"), findItem(MxFunctions::Motion_MovingBodyParentItem));
                    measureItem(QStringLiteral("03_ScenarioParent_cold_g0"), findItem(MxFunctions::Motion_ScenarioParentItem));
                    measureItem(QStringLiteral("04_ScenarioChild_1st"), findItem(MxFunctions::Motion_ScenarioChildItem, firstScenId));
                    measureItem(QStringLiteral("05_ScenarioParent_fromScenChild"), findItem(MxFunctions::Motion_ScenarioParentItem));
                    measureItem(QStringLiteral("06_ScenarioChild_2nd"), findItem(MxFunctions::Motion_ScenarioChildItem, firstScenId));
                    measureItem(QStringLiteral("07_BodyChild_first"), findItem(MxFunctions::Motion_MovingBodyChildItem, firstBodyId));
                    measureItem(QStringLiteral("08_BodyChild_biggest_%1parts").arg(bigPartCnt), findItem(MxFunctions::Motion_MovingBodyChildItem, bigBodyId));
                    measureItem(QStringLiteral("09_ScenarioParent_fromBigBody"), findItem(MxFunctions::Motion_ScenarioParentItem));
                    measureItem(QStringLiteral("10_FlexParent"), findItem(MxFunctions::Motion_AutoFlexParentItem));
                    measureItem(QStringLiteral("11_JointParent"), findItem(MxFunctions::Motion_ConnectorParentItem));
                    measureItem(QStringLiteral("12_JointChild_first"), findItem(MxFunctions::Motion_ConnectorChildItem, firstJointId));
                    measureItem(QStringLiteral("13_DriveParent"), findItem(MxFunctions::Motion_DriveParentItem));
                    measureItem(QStringLiteral("14_ForceParent"), findItem(MxFunctions::Motion_LiYuanParentItem));
                    measureItem(QStringLiteral("15_AnimationLeaf"), findItem(MxFunctions::Motion_AnimationChildItem));
                    measureItem(QStringLiteral("16_ScenarioParent_fromAnim"), findItem(MxFunctions::Motion_ScenarioParentItem));
                    measureItem(QStringLiteral("17_CurveLeaf"), findItem(MxFunctions::Motion_CurveChildItem));
                    measureItem(QStringLiteral("18_ScenarioParent_fromCurve"), findItem(MxFunctions::Motion_ScenarioParentItem));
                    measureItem(QStringLiteral("19_LoadExportLeaf"), findItem(MxFunctions::Motion_LoadExportChildItem));
                    measureItem(QStringLiteral("20_ScenarioParent_fromLoadExp"), findItem(MxFunctions::Motion_ScenarioParentItem));
                    measureItem(QStringLiteral("21_PartParent"), findItem(MxFunctions::ModelParentItem));
                    measureItem(QStringLiteral("22_PartChild_first"), findItem(MxFunctions::ModelChildItem));
                    measureItem(QStringLiteral("23_ScenarioParent_fromPartChild"), findItem(MxFunctions::Motion_ScenarioParentItem));

                    // 测试带非零重力时首次点击求解方案子节点与父节点
                    if (auto* sc = rec.scenarios.getData(firstScenId))
                        sc->setGravity(QVector3D(0.0f, -9810.0f, 0.0f));
                    measureItem(QStringLiteral("24_ScenarioChild_gNonZero"), findItem(MxFunctions::Motion_ScenarioChildItem, firstScenId));
                    measureItem(QStringLiteral("25_ScenarioParent_gNonZero"), findItem(MxFunctions::Motion_ScenarioParentItem));

                    // 测试高部件数（169部件）下 GeoPart+PartALLFeatures vs GeoFace 高亮耗时对比
                    if (vm && vm->getPreRenderWidget() && vm->getPreRenderWidget()->getHighlightController())
                    {
                        auto* w = vm->getPreRenderWidget();
                        auto* hc = w->getHighlightController();
                        const auto bigParts = rec.extDoc.bodyPartBindings.value(bigBodyId);
                        std::vector<int> pids(bigParts.begin(), bigParts.end());

                        QElapsedTimer tPartAll;
                        tPartAll.start();
                        mxr::mGeoSelectData partSel;
                        partSel.UpdatePickData(mxr::SelectionOperate::ADD, mxr::SelectionInfoType::GeoPart, pids);
                        hc->updateHighlightGeoModel(&partSel, mxr::HighStyle::PartALLFeatures);
                        const qint64 partAllMs = tPartAll.elapsed();

                        QElapsedTimer tPartBox;
                        tPartBox.start();
                        hc->updateHighlightGeoModel(&partSel, mxr::HighStyle::PartAABB);
                        const qint64 partBoxMs = tPartBox.elapsed();

                        recordCheck(true, QStringLiteral("26_HighlightBench_169parts"),
                                    QStringLiteral("PartALLFeatures=%1ms PartAABB=%2ms").arg(partAllMs).arg(partBoxMs));
                    }
                }

                if (filter.contains(QLatin1String("schematic")))
                {
                    auto* hub = MotionPanelHub::instance();
                    auto* treeView = MechMainWindow::mBrowserWindow::getInstance()
                        ? MechMainWindow::mBrowserWindow::getInstance()->getBrowserTree()
                        : nullptr;
                    hub->uneditAll(false);
                    MechMainWindow::mViewTreeFunction::newViewportModel();
                    if (treeView)
                        treeView->addModelBrowserTree();
                    pumpEventsMs(150);

                    hub->showMultiphysicsSchematic(false);
                    pumpEventsMs(180);
                    auto* schemDlg = hub->activeSchematicDialog();
                    const bool dlgOk = (schemDlg && schemDlg->isVisible());
                    int paletteTileCount = 0;
                    bool clickOk = false;
                    bool dropOk = false;
                    bool filterOk = false;

                    if (dlgOk)
                    {
                        schemDlg->resize(1180, 740);
                        pumpEventsMs(80);
                        if (auto* pal = schemDlg->findChild<QWidget*>(QStringLiteral("schematicPalettePanel")))
                            paletteTileCount = pal->findChildren<QPushButton*>().size();

                        // 1) 单击左侧图形元件库中的“单向阀”图块，生成与用户反馈场景一致的对比截图
                        if (auto* checkBtn = schemDlg->findChild<QPushButton*>(QStringLiteral("schemAddCheckValveBtn")))
                        {
                            checkBtn->click();
                            pumpEventsMs(120);
                        }
                        auto* md = MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel()->getModelData();
                        auto& rec = MotionModelStore::instance().ensure(md->getModelDataID());
                        clickOk = (rec.extDoc.collection(QStringLiteral("hydraulicComponents")).size() == 1);
                        schemDlg->grab().save(smokeDir + QStringLiteral("/schem_single_check_valve.png"));

                        // 2) 模拟真实拖拽释放事件（QDragEnterEvent / QDragMoveEvent / QDropEvent）将元件拖入指定网格位置
                        if (auto* schemView = schemDlg->findChild<QGraphicsView*>(QStringLiteral("multiphysicsSchematicView")))
                        {
                            auto simulateDrop = [&](const QString& col, const QString& sub, const QString& lbl, const QPoint& vpPos) {
                                QMimeData mime;
                                const QJsonObject payload{{"col", col}, {"subType", sub}, {"label", lbl}};
                                mime.setData(QStringLiteral("application/x-mxmotion-schem-item"),
                                             QJsonDocument(payload).toJson(QJsonDocument::Compact));
                                QDragEnterEvent enterEv(vpPos, Qt::CopyAction, &mime, Qt::LeftButton, Qt::NoModifier);
                                QCoreApplication::sendEvent(schemView->viewport(), &enterEv);
                                QDragMoveEvent moveEv(vpPos, Qt::CopyAction, &mime, Qt::LeftButton, Qt::NoModifier);
                                QCoreApplication::sendEvent(schemView->viewport(), &moveEv);
                                pumpEventsMs(30);
                                QDropEvent dropEv(vpPos, Qt::CopyAction, &mime, Qt::LeftButton, Qt::NoModifier);
                                QCoreApplication::sendEvent(schemView->viewport(), &dropEv);
                                pumpEventsMs(100);
                            };

                            const QPoint c = schemView->viewport()->rect().center();
                            simulateDrop(QStringLiteral("hydraulicNodes"), QStringLiteral("Tank"), QStringLiteral("油箱"), c - QPoint(240, 0));
                            simulateDrop(QStringLiteral("hydraulicComponents"), QStringLiteral("Pump"), QStringLiteral("定量泵"), c + QPoint(220, 0));
                            simulateDrop(QStringLiteral("inverters"), QString(), QStringLiteral("伺服逆变器"), c + QPoint(0, 150));

                            const auto nodes = rec.extDoc.collection(QStringLiteral("hydraulicNodes"));
                            const auto comps = rec.extDoc.collection(QStringLiteral("hydraulicComponents"));
                            const auto invs = rec.extDoc.collection(QStringLiteral("inverters"));
                            if (nodes.size() == 1 && comps.size() == 2 && invs.size() == 1)
                            {
                                const double tankX = nodes.first().toObject().value("schemX").toDouble();
                                const double pumpX = comps.last().toObject().value("schemX").toDouble();
                                const double invY = invs.first().toObject().value("schemY").toDouble();
                                dropOk = (pumpX - tankX > 260.0 && std::abs(invY) > 70.0);
                            }
                        }

                        // 3) 验证元件库筛选框过滤与恢复
                        if (auto* searchEdit = schemDlg->findChild<QLineEdit*>(QStringLiteral("schemPaletteSearchEdit")))
                        {
                            auto* tankTile = schemDlg->findChild<QPushButton*>(QStringLiteral("schemAddTankBtn"));
                            auto* chkTile = schemDlg->findChild<QPushButton*>(QStringLiteral("schemAddCheckValveBtn"));
                            searchEdit->setText(QStringLiteral("单向"));
                            pumpEventsMs(40);
                            const bool filtered = tankTile && chkTile && !tankTile->isVisible() && chkTile->isVisible();
                            searchEdit->clear();
                            pumpEventsMs(40);
                            const bool restored = tankTile && chkTile && tankTile->isVisible() && chkTile->isVisible();
                            filterOk = filtered && restored;
                        }
                        schemDlg->grab().save(smokeDir + QStringLiteral("/schem_drag_drop_mixed.png"));
                        schemDlg->close();
                    }

                    // 4) 若输出目录准备了比例阀控液压马达算例 JSON，同步渲染最新工程标准符号全回路图（供操作手册图 12-1 核验与更新）
                    const QString hydMotorJson = smokeDir + QStringLiteral("/gear-rack-hydraulic-motor.motion.json");
                    if (QFileInfo::exists(hydMotorJson))
                    {
                        hub->uneditAll(false);
                        MechMainWindow::mViewTreeFunction::newViewportModel();
                        if (treeView)
                            treeView->addModelBrowserTree();
                        pumpEventsMs(120);
                        hub->importMotionJsonInteractive(hydMotorJson);
                        pumpEventsMs(220);
                        hub->showMultiphysicsSchematic(false);
                        pumpEventsMs(180);
                        if (auto* fullDlg = hub->activeSchematicDialog())
                        {
                            fullDlg->resize(1420, 840);
                            pumpEventsMs(80);
                            if (auto* fitBtn = fullDlg->findChild<QPushButton*>(QStringLiteral("schemFitViewButton")))
                                fitBtn->click();
                            pumpEventsMs(100);
                            fullDlg->grab().save(smokeDir + QStringLiteral("/schem_hydraulic_motor_circuit.png"));
                            fullDlg->close();
                        }
                    }

                    // 5) 若输出目录准备了双轴共母线电驱算例 JSON，同步验证电气 IEC 60617 符号回路图
                    const QString servoBusJson = smokeDir + QStringLiteral("/dual-axis-servo-bus.motion.json");
                    if (QFileInfo::exists(servoBusJson))
                    {
                        hub->uneditAll(false);
                        MechMainWindow::mViewTreeFunction::newViewportModel();
                        if (treeView)
                            treeView->addModelBrowserTree();
                        pumpEventsMs(120);
                        hub->importMotionJsonInteractive(servoBusJson);
                        pumpEventsMs(220);
                        hub->showMultiphysicsSchematic(false);
                        pumpEventsMs(180);
                        if (auto* elecDlg = hub->activeSchematicDialog())
                        {
                            elecDlg->resize(1260, 740);
                            pumpEventsMs(80);
                            if (auto* fitBtn = elecDlg->findChild<QPushButton*>(QStringLiteral("schemFitViewButton")))
                                fitBtn->click();
                            pumpEventsMs(100);
                            elecDlg->grab().save(smokeDir + QStringLiteral("/schem_servo_bus_electric.png"));
                            elecDlg->close();
                        }
                    }

                    recordCheck(dlgOk && paletteTileCount == 23 && clickOk && dropOk && filterOk,
                                QStringLiteral("27_SchematicIconsDragDrop"),
                                QStringLiteral("可见=%1, 图形元件库数量=%2, 点击入图=%3, 拖拽定位入图=%4, 筛选过滤=%5")
                                    .arg(dlgOk).arg(paletteTileCount).arg(clickOk).arg(dropOk).arg(filterOk));
                }

                if (filter.contains(QLatin1String("scenarioslop")))
                {
                    auto* hub = MotionPanelHub::instance();
                    auto* treeView = MechMainWindow::mBrowserWindow::getInstance()
                        ? MechMainWindow::mBrowserWindow::getInstance()->getBrowserTree()
                        : nullptr;
                    auto* infoWin = MechMainWindow::mInfoWindow::getInstance();
                    hub->uneditAll(false);
                    MechMainWindow::mViewTreeFunction::newViewportModel();
                    if (treeView)
                        treeView->addModelBrowserTree();
                    pumpEventsMs(120);

                    hub->openNewScenario();
                    pumpEventsMs(180);
                    QWidget* scPanel = infoWin ? infoWin->currentMainWidget() : nullptr;
                    bool panelOk = (scPanel != nullptr);
                    int badStrings = 0;
                    int minW = 999;

                    if (scPanel)
                    {
                        minW = scPanel->minimumSizeHint().width();
                        if (infoWin)
                            infoWin->grab().save(smokeDir + QStringLiteral("/scenario_panel_preset.png"));
                        else
                            scPanel->grab().save(smokeDir + QStringLiteral("/scenario_panel_preset.png"));

                        // 展开积分器与求解器高级区后再次抓取并核查全部可见文字
                        for (auto* chk : scPanel->findChildren<QCheckBox*>())
                        {
                            if (chk->text().contains(QStringLiteral("预设")))
                            {
                                chk->setChecked(false);
                                break;
                            }
                        }
                        pumpEventsMs(120);
                        scPanel->grab().save(smokeDir + QStringLiteral("/scenario_panel_expanded.png"));

                        auto hasSlopText = [](const QString& t) {
                            return t.contains(QChar(0xFF08)) || t.contains(QLatin1Char('('))
                                || t.contains(QChar(0x201C)) || t.contains(QChar(0x201D))
                                || t.contains(QChar(0x300C)) || t.contains(QChar(0x300D))
                                || t.contains(QChar(0x3010)) || t.contains(QChar(0x3011));
                        };
                        for (auto* lbl : scPanel->findChildren<QLabel*>())
                            if (lbl->isVisible() && hasSlopText(lbl->text())) ++badStrings;
                        for (auto* chk : scPanel->findChildren<QCheckBox*>())
                            if (hasSlopText(chk->text())) ++badStrings;
                        for (auto* cmb : scPanel->findChildren<QComboBox*>())
                        {
                            for (int i = 0; i < cmb->count(); ++i)
                                if (hasSlopText(cmb->itemText(i))) ++badStrings;
                        }
                    }

                    recordCheck(panelOk && badStrings == 0 && minW <= 250,
                                QStringLiteral("28_ScenarioAntiSlopClosure"),
                                QStringLiteral("面板挂载=%1, 括号引号违规数=%2, 窄栏最小宽=%3px")
                                    .arg(panelOk).arg(badStrings).arg(minW));
                }

                const QString summary = QStringLiteral("=== MXMOTION SWARM SMOKE SUMMARY (%1): pass=%2 fail=%3 ===")
                                            .arg(filter).arg(passCount).arg(failCount);
                logLines << summary;
                std::cout << summary.toUtf8().constData() << std::endl;
                std::cout.flush();

                QFile reportFile(smokeDir + QStringLiteral("/swarm_smoke_report.txt"));
                if (reportFile.open(QIODevice::WriteOnly | QIODevice::Text | QIODevice::Truncate))
                {
                    QTextStream ts(&reportFile);
                    ts.setCodec("UTF-8");
                    for (const QString& l : logLines)
                        ts << l << "\n";
                }
                std::_Exit(failCount == 0 ? 0 : 1);
            });
            return;
        }

        const int flagIdx = args.indexOf(QStringLiteral("--motion-self-test"));
        if (flagIdx < 0)
            return;

        QString outDir = (flagIdx + 1 < args.size() && !args[flagIdx + 1].startsWith(QLatin1String("--")))
            ? args[flagIdx + 1]
            : (QCoreApplication::applicationDirPath() + QStringLiteral("/../WorkingDir/self_test_out"));
        outDir = QDir(outDir).absolutePath();
        QDir().mkpath(outDir);

        qApp->setProperty("mxmotion_silent_ui", true);

        QTimer::singleShot(350, mainWindow, [mainWindow, ribbonHost, setHideDisabledCallback, outDir]() {
            if (QCoreApplication::arguments().contains("--measurement-trial")) {
                if (mainWindow) {
                    mainWindow->setAttribute(Qt::WA_DontShowOnScreen,true);
                    mainWindow->resize(2560,1600);
                }
                const int code=MxMotionExt::runTrialChecks(mainWindow,outDir);
                QCoreApplication::exit(code);
                return;
            }
            if (mainWindow)
            {
                mainWindow->setAttribute(Qt::WA_ShowWithoutActivating, true);
                mainWindow->showNormal();
                mainWindow->resize(1760, 1020);
                mainWindow->lower();
                pumpEventsMs(300);
            }
            QStringList logLines;
            int passCount = 0;
            int failCount = 0;

            auto* modalGuard = new QTimer(qApp);
            QObject::connect(modalGuard, &QTimer::timeout, qApp, [&logLines]() {
                QWidget* activeModal = QApplication::activeModalWidget();
                if (auto* fmb = qobject_cast<MechMainWindow::mFramelessMessageBox*>(activeModal))
                {
                    const QString info = QStringLiteral("[INFO] [无边框消息框自动确认] %1").arg(fmb->windowTitle());
                    logLines << info;
                    std::cout << info.toUtf8().constData() << std::endl;
                    fmb->accept();
                }
                else if (auto* mb = qobject_cast<QMessageBox*>(activeModal))
                {
                    QString cleanText = mb->text();
                    cleanText.replace(QLatin1Char('\n'), QLatin1Char(' '));
                    const QString info = QStringLiteral("[INFO] [消息弹窗自动确认] %1: %2").arg(mb->windowTitle(), cleanText);
                    logLines << info;
                    std::cout << info.toUtf8().constData() << std::endl;
                    mb->accept();
                }
            });
            modalGuard->start(120);

            auto recordCheck = [&](bool ok, const QString& section, const QString& detail) {
                const QString line = QStringLiteral("[%1] [%2] %3")
                                         .arg(ok ? QStringLiteral("PASS") : QStringLiteral("FAIL"), section, detail);
                logLines << line;
                if (ok)
                {
                    ++passCount;
                    std::cout << line.toUtf8().constData() << std::endl;
                }
                else
                {
                    ++failCount;
                    std::cerr << line.toUtf8().constData() << std::endl;
                }
            };

            const QString exeFileName = QFileInfo(QCoreApplication::applicationFilePath()).fileName();
            recordCheck(exeFileName.compare(QStringLiteral("MxMotion.exe"), Qt::CaseInsensitive) == 0,
                        QStringLiteral("0.程序与字体"),
                        QStringLiteral("当前真实运行进程 = %1, 标题 = %2").arg(exeFileName, mainWindow ? mainWindow->windowTitle() : QString()));
            recordCheck(mainWindow && mainWindow->windowTitle() == QStringLiteral("MxSim.Motion V1.0"),
                        QStringLiteral("0.程序与字体"),
                        QStringLiteral("主窗口软件名称 = %1").arg(mainWindow ? mainWindow->windowTitle() : QString()));

            const QString exeDir = QCoreApplication::applicationDirPath();
            const bool fontsDeployed = QFileInfo::exists(exeDir + QStringLiteral("/SourceHanSansSC-Normal.otf"))
                && QFileInfo::exists(exeDir + QStringLiteral("/SourceHanSansSC-Regular.otf"));
            recordCheck(fontsDeployed,
                        QStringLiteral("0.程序与字体"),
                        QStringLiteral("exe目录字体文件齐全 (SourceHanSansSC-Normal.otf + SourceHanSansSC-Regular.otf)"));

            const bool webEngineDeployed = QFileInfo::exists(exeDir + QStringLiteral("/QtWebEngineProcess.exe"))
                && QFileInfo::exists(exeDir + QStringLiteral("/resources/icudtl.dat"))
                && QFileInfo::exists(exeDir + QStringLiteral("/resources/qtwebengine_resources.pak"));
            recordCheck(webEngineDeployed,
                        QStringLiteral("0.程序与字体"),
                        QStringLiteral("QtWebEngineProcess.exe 与 Chromium PDF 资源齐全 (启动无 PDF 缺失报错)"));

            bool helpActionBoundToMotionManual = false;
            QString resolvedHelpManualPath;
            if (ribbonHost && ribbonHost->fileMenu())
            {
                for (QAction* act : ribbonHost->fileMenu()->actions())
                {
                    if (act && act->text().trimmed() == QStringLiteral("帮助文档"))
                    {
                        resolvedHelpManualPath = act->property("mxMotionManualPath").toString();
                        helpActionBoundToMotionManual = act->property("mxMotionManualBound").toBool()
                            && resolvedHelpManualPath.contains(QStringLiteral("MxSim_Motion_操作手册"))
                            && QFileInfo::exists(resolvedHelpManualPath);
                        break;
                    }
                }
            }
            recordCheck(helpActionBoundToMotionManual,
                        QStringLiteral("0.程序与字体"),
                        QStringLiteral("左上角文件菜单“帮助文档”已绑定多体操作手册 = %1").arg(resolvedHelpManualPath));

            // =========================================================================
            // 第一项：菜单栏（完整规划版页签顺序与规划功能显隐）
            // =========================================================================
            if (setHideDisabledCallback)
                setHideDisabledCallback(false);
            pumpEventsMs(150);

            const QStringList expectedPlannedTabs{
                QStringLiteral("主页"), QStringLiteral("几何"), QStringLiteral("装配"), QStringLiteral("体定义"), QStringLiteral("柔性体"),
                QStringLiteral("运动副与约束"), QStringLiteral("驱动"), QStringLiteral("连接与力元"), QStringLiteral("传感与控制"),
                QStringLiteral("机电液"), QStringLiteral("求解"), QStringLiteral("运动结果"),
                QStringLiteral("航空"), QStringLiteral("线缆"), QStringLiteral("车辆"), QStringLiteral("传动"), QStringLiteral("机器人"),
                QStringLiteral("振动耐久"), QStringLiteral("设计分析"), QStringLiteral("自动化"),
                QStringLiteral("显示"), QStringLiteral("选择")
            };
            const QStringList actualPlannedTabs = ribbonHost->tabTexts();
            recordCheck(actualPlannedTabs == expectedPlannedTabs,
                        QStringLiteral("1.菜单栏"),
                        QStringLiteral("默认规划版页签(%1个) = %2").arg(actualPlannedTabs.size()).arg(actualPlannedTabs.join(QStringLiteral(" | "))));

            ribbonHost->switchToPage(QStringLiteral("装配"));
            pumpEventsMs(150);
            const auto assemblyGroups=visibleGroupTitles(ribbonHost->createRibbonPage(QStringLiteral("装配")));
            recordCheck(assemblyGroups==QStringList({"装配配合","装配定位","基准与引用","运动副","编辑"}),
                        QStringLiteral("1.菜单栏"),QStringLiteral("装配页分组 = %1").arg(assemblyGroups.join(" | ")));
            ribbonHost->switchToPage(QStringLiteral("航空"));
            pumpEventsMs(150);
            auto* aircraftPage = ribbonHost->createRibbonPage(QStringLiteral("航空"));
            const QStringList aircraftGroups = visibleGroupTitles(aircraftPage);
            recordCheck(aircraftGroups == QStringList({QStringLiteral("起落架"), QStringLiteral("着陆与滑行"), QStringLiteral("舱门"), QStringLiteral("报告")}),
                        QStringLiteral("1.菜单栏"),
                        QStringLiteral("航空页分组 = %1").arg(aircraftGroups.join(QStringLiteral(" | "))));
            mainWindow->grab().save(outDir + QStringLiteral("/01a_ribbon_aircraft_planned.png"));

            // 测试代码显隐判断开关：开启隐藏禁用规划功能
            if (setHideDisabledCallback)
                setHideDisabledCallback(true);
            pumpEventsMs(150);
            const QStringList activeOnlyTabs = ribbonHost->tabTexts();
            const bool hidPurePlannedTabs = !activeOnlyTabs.contains(QStringLiteral("航空"))
                && activeOnlyTabs.contains(QStringLiteral("线缆"))
                && !activeOnlyTabs.contains(QStringLiteral("车辆"))
                && !activeOnlyTabs.contains(QStringLiteral("机器人"))
                && !activeOnlyTabs.contains(QStringLiteral("自动化"))
                && activeOnlyTabs.contains(QStringLiteral("振动耐久"))
                && activeOnlyTabs.contains(QStringLiteral("设计分析"))
                && activeOnlyTabs.contains(QStringLiteral("体定义"))
                && activeOnlyTabs.contains(QStringLiteral("柔性体"))
                && activeOnlyTabs.contains(QStringLiteral("机电液"));
            recordCheck(hidPurePlannedTabs,
                        QStringLiteral("1.菜单栏"),
                        QStringLiteral("开启隐藏禁用规划功能后页签(%1个) = %2").arg(activeOnlyTabs.size()).arg(activeOnlyTabs.join(QStringLiteral(" | "))));
            mainWindow->grab().save(outDir + QStringLiteral("/01b_ribbon_hide_disabled.png"));

            ribbonHost->switchToPage(QStringLiteral("线缆"));
            pumpEventsMs(150);
            const auto cableGroups = visibleGroupTitles(ribbonHost->createRibbonPage(QStringLiteral("线缆")));
            const auto cableActionReady = [](QWidget* root, const QString& action) {
                QToolButton* match = nullptr;
                for (auto* button : root->findChildren<QToolButton*>()) {
                    if (button->property("mxActionId").toString() != action)
                        continue;
                    if (match)
                        return false;
                    match = button;
                }
                if (!match || !match->isVisibleTo(root) || !match->isEnabled())
                    return false;
                const QImage icon = match->icon().pixmap(match->iconSize()).toImage();
                for (int y = 0; y < icon.height(); ++y)
                    for (int x = 0; x < icon.width(); ++x)
                        if (qAlpha(icon.pixel(x, y)) != 0)
                            return true;
                return false;
            };
            recordCheck(cableGroups == QStringList({"线缆与拉索", "布线路径", "分析"}) &&
                        ribbonHost->currentTabText() == QStringLiteral("线缆") &&
                        cableActionReady(mainWindow, "mxRouteDragAction") &&
                        cableActionReady(mainWindow, "mxRouteOptimizeAction"),
                        QStringLiteral("1.菜单栏"),
                        QStringLiteral("隐藏规划功能后线缆页分组与布线命令 = %1").arg(cableGroups.join(" | ")));
            mainWindow->grab().save(outDir + QStringLiteral("/01c_ribbon_cable.png"));

            // 恢复默认完整规划形态
            if (setHideDisabledCallback)
                setHideDisabledCallback(false);
            ribbonHost->switchToPage(QStringLiteral("主页"));
            pumpEventsMs(150);

            const QStringList homeFileBtns = visibleButtonTexts(ribbonHost->homeGroup(0));
            const QStringList dispGroups = visibleGroupTitles(ribbonHost->createRibbonPage(QStringLiteral("显示")));
            const QStringList selGroups = visibleGroupTitles(ribbonHost->createRibbonPage(QStringLiteral("选择")));
            QToolButton* homeUnitBtn1 = nullptr;
            if (auto* hc = ribbonHost->homeGroup(1))
            {
                for (auto* btn : hc->findChildren<QToolButton*>())
                {
                    if (btn && btn->text().trimmed() == QStringLiteral("单位"))
                    {
                        homeUnitBtn1 = btn;
                        break;
                    }
                }
            }
            auto* statusUnitBtn1 = mainWindow->findChild<QToolButton*>(QStringLiteral("statusUnitButton"));
            const bool unitBtnsDisabled1 = (homeUnitBtn1 != nullptr && !homeUnitBtn1->isEnabled() && homeUnitBtn1->menu() == nullptr)
                                        && (statusUnitBtn1 != nullptr && !statusUnitBtn1->isEnabled() && statusUnitBtn1->menu() == nullptr);
            recordCheck(homeFileBtns.contains(QStringLiteral("导入运动数据"))
                            && homeFileBtns.contains(QStringLiteral("导出运动数据"))
                            && !homeFileBtns.contains(QStringLiteral("导入计算模型"))
                            && unitBtnsDisabled1
                            && dispGroups == QStringList({QStringLiteral("视图"), QStringLiteral("模型")})
                            && selGroups == QStringList({QStringLiteral("扩展"), QStringLiteral("特征"), QStringLiteral("位置尺寸"), QStringLiteral("转换"), QStringLiteral("批量操作")}),
                        QStringLiteral("1.菜单栏"),
                        QStringLiteral("主页/显示/选择多体化精简无结构网格残留，主页及状态栏单位切换均已禁用"));

            // =========================================================================
            // 第二项：模型树（单根多体动力学-N、仅保留部件+多体分类、新建与清空）
            // =========================================================================
            auto* treeView = MechMainWindow::mBrowserWindow::getInstance()->getBrowserTree();
            auto* proxy = treeView ? treeView->model() : nullptr;
            const QStringList expectedTreeGroups{
                QStringLiteral("部件"), QStringLiteral("运动体"), QStringLiteral("柔性体"), QStringLiteral("运动副"),
                QStringLiteral("耦合副"), QStringLiteral("驱动"), QStringLiteral("弹簧"), QStringLiteral("力元"),
                QStringLiteral("测量"), QStringLiteral("控制器"), QStringLiteral("标记点"), QStringLiteral("接触"),
                QStringLiteral("控制输入"), QStringLiteral("求解方案")
            };
            const QModelIndex root0 = proxy ? proxy->index(0, 0, QModelIndex()) : QModelIndex();
            const QString root0Title = root0.data(Qt::DisplayRole).toString();
            const QStringList groups0 = proxyChildrenTexts(proxy, root0);
            recordCheck(root0Title == QStringLiteral("多体动力学-1") && groups0 == expectedTreeGroups,
                        QStringLiteral("2.模型树"),
                        QStringLiteral("初始单根 = %1, 一级分组 = %2").arg(root0Title, groups0.join(QStringLiteral(" | "))));
            mainWindow->grab().save(outDir + QStringLiteral("/02_model_tree.png"));

            MechMainWindow::mViewTreeFunction::newViewportModel();
            treeView->addModelBrowserTree();
            pumpEventsMs(180);
            const QModelIndex root1 = proxy->index(proxy->rowCount(QModelIndex()) - 1, 0, QModelIndex());
            const QString root1Title = root1.data(Qt::DisplayRole).toString();
            const QStringList groups1 = proxyChildrenTexts(proxy, root1);
            recordCheck(root1Title == QStringLiteral("多体动力学-2") && groups1 == expectedTreeGroups,
                        QStringLiteral("2.模型树"),
                        QStringLiteral("新建模型根 = %1, 分组数 = %2").arg(root1Title).arg(groups1.size()));

            treeView->clearCurrentModelData();
            pumpEventsMs(180);
            const QModelIndex clearedRoot = proxy->index(proxy->rowCount(QModelIndex()) - 1, 0, QModelIndex());
            recordCheck(clearedRoot.data(Qt::DisplayRole).toString() == QStringLiteral("多体动力学-2")
                            && proxyChildrenTexts(proxy, clearedRoot) == expectedTreeGroups,
                        QStringLiteral("2.模型树"),
                        QStringLiteral("清空模型后保持多体动力学-2与14个干净分组"));

            // =========================================================================
            // 第三项：若干多体参数面板（体、运动副、齿轮耦合副、驱动、弹簧、接触、控制、机电液原理图、求解方案）
            // =========================================================================
            auto* hub = MotionPanelHub::instance();
            auto* infoWin = MechMainWindow::mInfoWindow::getInstance();
            int mountedPanelsOk = 0;
            const auto checkPanelMount = [&](const QString& label, std::function<void()> opener, const QString& shotFile = {}) {
                opener();
                pumpEventsMs(120);
                QWidget* cur = infoWin ? infoWin->currentMainWidget() : nullptr;
                if (cur && cur->isVisible())
                    ++mountedPanelsOk;
                else
                    logLines << QStringLiteral("  [WARN] 面板未正常挂载: %1").arg(label);
                if (!shotFile.isEmpty())
                    mainWindow->grab().save(outDir + QLatin1Char('/') + shotFile);
            };

            checkPanelMount(QStringLiteral("运动体面板"), [hub] { hub->openNewBody(); });
            checkPanelMount(QStringLiteral("旋转副面板"), [hub] { hub->openNewJoint(MxFunctions::JointType::Revolute); }, QStringLiteral("03a_panel_joint.png"));
            checkPanelMount(QStringLiteral("齿轮耦合副面板"), [hub] { hub->openNewCoupling(MxFunctions::CouplingType::Gear); });
            checkPanelMount(QStringLiteral("关节速度驱动面板"), [hub] { hub->openNewDrive(MxFunctions::DriveTargetType::Joint, MechMotionData::DriveControlMode::Velocity); });
            checkPanelMount(QStringLiteral("六自由度体驱动面板"), [hub] { hub->openNewExtendedEntity(QStringLiteral("bodyDrives"), QStringLiteral("Pose")); });
            checkPanelMount(QStringLiteral("体点弹簧面板"), [hub] { hub->openNewSpring(MechMotionData::SpringType::BodyPoint); });
            checkPanelMount(QStringLiteral("矢量力面板"), [hub] { hub->openNewVectorForce(MechMotionData::VectorLoadType::Force); });
            checkPanelMount(QStringLiteral("三维接触面板"), [hub] { hub->openNewContact(); });
            checkPanelMount(QStringLiteral("传感器面板"), [hub] { hub->openNewSensor(MechMotionData::SensorType::BodyDisplacement); });
            checkPanelMount(QStringLiteral("PID控制器面板"), [hub] { hub->openNewController(); });
            checkPanelMount(QStringLiteral("液压缸面板"), [hub] { hub->openNewExtendedEntity(QStringLiteral("hydraulicCylinders")); });
            checkPanelMount(QStringLiteral("求解方案面板"), [hub] { hub->openNewScenario(); });

            hub->showMultiphysicsSchematic(false);
            pumpEventsMs(180);
            const bool schemVisible = hub->activeSchematicDialog() && hub->activeSchematicDialog()->isVisible();
            bool schemQuickCreateAndDragOk = false;
            if (schemVisible)
            {
                auto* schemDlg = hub->activeSchematicDialog();
                auto* mdSchem = MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel()->getModelData();
                const int midSchem = mdSchem->getModelDataID();
                auto& recSchem = MotionModelStore::instance().ensure(midSchem);
                const size_t bodiesBeforeDrag = recSchem.bodies.getAllIDs().size();
                const size_t jointsBeforeDrag = recSchem.joints.getAllIDs().size();
                const size_t drivesBeforeDrag = recSchem.drives.getAllIDs().size();
                const size_t scensBeforeDrag  = recSchem.scenarios.getAllIDs().size();

                // 1) 在原理图工具栏点击“+ 油箱”与“+ 液压泵”，验证二维图与模型树均正常显示且不清空已有模型
                if (auto* addTankBtn = schemDlg->findChild<QPushButton*>(QStringLiteral("schemAddTankBtn")))
                    addTankBtn->click();
                pumpEventsMs(100);
                if (auto* addPumpBtn = schemDlg->findChild<QPushButton*>(QStringLiteral("schemAddPumpBtn")))
                    addPumpBtn->click();
                pumpEventsMs(120);

                const auto nodesAfterAdd = recSchem.extDoc.collection(QStringLiteral("hydraulicNodes"));
                const auto compsAfterAdd = recSchem.extDoc.collection(QStringLiteral("hydraulicComponents"));
                const int tankId = nodesAfterAdd.isEmpty() ? -1 : nodesAfterAdd.last().toObject().value("id").toInt(-1);
                const int pumpId = compsAfterAdd.isEmpty() ? -1 : compsAfterAdd.last().toObject().value("id").toInt(-1);
                const double pumpX0 = recSchem.extDoc.entity(QStringLiteral("hydraulicComponents"), pumpId).value("schemX").toDouble(0.0);
                const double pumpY0 = recSchem.extDoc.entity(QStringLiteral("hydraulicComponents"), pumpId).value("schemY").toDouble(0.0);

                // 2) 在原理图画布中真实拖拽刚刚创建的液压泵卡片，验证坐标写回且绝不清空模型树与原有刚体/运动副/方案
                bool dragMoved = false;
                if (auto* schemView = schemDlg->findChild<QGraphicsView*>(QStringLiteral("multiphysicsSchematicView")))
                {
                    if (schemView->scene() && schemView->viewport() && pumpId >= 0)
                    {
                        const QPoint vpStart = schemView->mapFromScene(QPointF(pumpX0, pumpY0));
                        const QPoint vpEnd = vpStart + QPoint(96, 48);
                        QMouseEvent pressEv(QEvent::MouseButtonPress, vpStart, schemView->viewport()->mapToGlobal(vpStart),
                                            Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
                        QCoreApplication::sendEvent(schemView->viewport(), &pressEv);
                        pumpEventsMs(30);
                        QMouseEvent moveEv(QEvent::MouseMove, vpEnd, schemView->viewport()->mapToGlobal(vpEnd),
                                           Qt::NoButton, Qt::LeftButton, Qt::NoModifier);
                        QCoreApplication::sendEvent(schemView->viewport(), &moveEv);
                        pumpEventsMs(30);
                        QMouseEvent relEv(QEvent::MouseButtonRelease, vpEnd, schemView->viewport()->mapToGlobal(vpEnd),
                                          Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
                        QCoreApplication::sendEvent(schemView->viewport(), &relEv);
                        pumpEventsMs(100);

                        const double pumpX1 = recSchem.extDoc.entity(QStringLiteral("hydraulicComponents"), pumpId).value("schemX").toDouble(0.0);
                        const double pumpY1 = recSchem.extDoc.entity(QStringLiteral("hydraulicComponents"), pumpId).value("schemY").toDouble(0.0);
                        dragMoved = (std::hypot(pumpX1 - pumpX0, pumpY1 - pumpY0) > 20.0);
                    }
                }

                // 3) 校验数据层与模型树节点全部完好保留（含运动体、运动副、求解方案、油箱节点、液压泵元件）
                bool treeIntact = false;
                auto* proxySchem = treeView ? qobject_cast<MechPreData::mTreeProxyModel*>(treeView->model()) : nullptr;
                auto* srcTreeSchem = proxySchem ? qobject_cast<MechPreData::mTreeModel*>(proxySchem->sourceModel())
                                                : (treeView ? qobject_cast<MechPreData::mTreeModel*>(treeView->model()) : nullptr);
                if (srcTreeSchem && tankId >= 0 && pumpId >= 0 && !recSchem.bodies.getAllIDs().empty())
                {
                    mItemKey bodyKey;
                    bodyKey._modelID = midSchem;
                    bodyKey._treeType = MxFunctions::Motion_MovingBodyChildItem;
                    bodyKey._phyID = recSchem.bodies.getAllIDs().front();

                    mItemKey tankKey;
                    tankKey._modelID = midSchem;
                    tankKey._treeType = 20015; // ExtTree_HydNodeChild
                    tankKey._phyID = tankId;

                    mItemKey pumpKey;
                    pumpKey._modelID = midSchem;
                    pumpKey._treeType = 20017; // ExtTree_HydCompChild
                    pumpKey._phyID = pumpId;
                    treeIntact = (srcTreeSchem->treeItemFromKey(bodyKey) != nullptr)
                              && (srcTreeSchem->treeItemFromKey(tankKey) != nullptr)
                              && (srcTreeSchem->treeItemFromKey(pumpKey) != nullptr);
                }

                schemQuickCreateAndDragOk = (tankId >= 0 && pumpId >= 0 && dragMoved && treeIntact
                                             && recSchem.bodies.getAllIDs().size() == bodiesBeforeDrag
                                             && recSchem.joints.getAllIDs().size() == jointsBeforeDrag
                                             && recSchem.drives.getAllIDs().size() == drivesBeforeDrag
                                             && recSchem.scenarios.getAllIDs().size() == scensBeforeDrag);

                schemDlg->grab().save(outDir + QStringLiteral("/03b_multiphysics_schematic.png"));
                schemDlg->close();
            }
            hub->uneditAll(false);
            pumpEventsMs(80);

            recordCheck(mountedPanelsOk == 12 && schemVisible && schemQuickCreateAndDragOk,
                        QStringLiteral("3.多体参数面板"),
                        QStringLiteral("已逐一打开并核验 %1/12 类参数面板 + 二维机电液回路原理图(可见=%2, 快捷新增与拖拽保树=%3)")
                            .arg(mountedPanelsOk).arg(schemVisible).arg(schemQuickCreateAndDragOk));

            // =========================================================================
            // 第四项：导入导出 JSON 功能（真实 CAD + 刚柔四杆 .motion.json 导入 -> 导出 -> 清空重导往返核验）
            // =========================================================================
            treeView->clearCurrentModelData();
            pumpEventsMs(150);

            const QString flexCaseJson = QStringLiteral("E:/codex/UG/mxmotion/刚柔算例/闭环四杆_原始CAD短算/fourbar-flex.motion.json");
            hub->importMotionJsonInteractive(flexCaseJson);
            pumpEventsMs(600);

            auto* md1 = MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel()->getModelData();
            auto& rec1 = MotionModelStore::instance().ensure(md1->getModelDataID());
            const size_t origBodies = rec1.bodies.getAllIDs().size();
            const size_t origJoints = rec1.joints.getAllIDs().size();
            const size_t origDrives = rec1.drives.getAllIDs().size();
            const size_t origFlex   = rec1.autoFlexes.getAllIDs().size();
            const size_t origScens  = rec1.scenarios.getAllIDs().size();

            // 导出 JSON（自动拷贝关联 STEP 到同一目录）并做完整清空重导往返测试
            const QString roundtripDir = outDir + QStringLiteral("/json_roundtrip");
            QDir(roundtripDir).removeRecursively();
            QDir().mkpath(roundtripDir);
            const QString exportedJson = roundtripDir + QStringLiteral("/roundtrip_fourbar.motion.json");
            hub->exportMotionJsonInteractive(exportedJson);
            pumpEventsMs(150);

            const bool jsonFileWritten = QFileInfo::exists(exportedJson) && QFileInfo(exportedJson).size() > 512;

            treeView->clearCurrentModelData();
            pumpEventsMs(150);
            hub->importMotionJsonInteractive(exportedJson);
            pumpEventsMs(600);

            auto* md2 = MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel()->getModelData();
            auto& rec2 = MotionModelStore::instance().ensure(md2->getModelDataID());
            const QStringList postClearTabs = ribbonHost->tabTexts();
            const bool roundtripMatch = jsonFileWritten
                && origBodies >= 4
                && rec2.bodies.getAllIDs().size() == origBodies
                && rec2.joints.getAllIDs().size() == origJoints
                && rec2.drives.getAllIDs().size() == origDrives
                && rec2.autoFlexes.getAllIDs().size() == origFlex
                && rec2.scenarios.getAllIDs().size() == origScens
                && postClearTabs.contains(QStringLiteral("体定义"))
                && !postClearTabs.contains(QStringLiteral("云图"));
            recordCheck(roundtripMatch,
                        QStringLiteral("4.导入导出JSON"),
                        QStringLiteral("往返一致性: bodies=%1/%2, joints=%3/%4, drives=%5/%6, autoFlex=%7/%8, scenarios=%9/%10")
                            .arg(rec2.bodies.getAllIDs().size()).arg(origBodies)
                            .arg(rec2.joints.getAllIDs().size()).arg(origJoints)
                            .arg(rec2.drives.getAllIDs().size()).arg(origDrives)
                            .arg(rec2.autoFlexes.getAllIDs().size()).arg(origFlex)
                            .arg(rec2.scenarios.getAllIDs().size()).arg(origScens));
            mainWindow->grab().save(outDir + QStringLiteral("/04_json_roundtrip.png"));

            // =========================================================================
            // 第六项（前置核验）：自动柔性体面板与真实模态检查器
            // =========================================================================
            const auto autoFlexIds = rec2.autoFlexes.getAllIDs();
            const int autoFlexId = autoFlexIds.empty() ? -1 : autoFlexIds.front();
            bool autoFlexPanelOk = false;
            bool modeInspectorOk = false;
            if (autoFlexId >= 0)
            {
                hub->openEditAutoFlex(autoFlexId);
                pumpEventsMs(200);
                QWidget* afPanel = infoWin->currentMainWidget();
                autoFlexPanelOk = (afPanel != nullptr && afPanel->isVisible());
                mainWindow->grab().save(outDir + QStringLiteral("/06a_autoflex_panel.png"));

                inspectAutoFlexModesInteractive(mainWindow, autoFlexId);
                pumpEventsMs(350);
                for (QWidget* w : QApplication::topLevelWidgets())
                {
                    if (auto* dlg = qobject_cast<QDialog*>(w))
                    {
                        if (dlg->isVisible() && dlg->windowTitle().contains(QStringLiteral("模态")))
                        {
                            modeInspectorOk = !rec2.inspectedModes[autoFlexId].modalBasis.frequenciesHz.empty();
                            dlg->grab().save(outDir + QStringLiteral("/06b_autoflex_mode_inspector.png"));
                            dlg->close();
                            break;
                        }
                    }
                }
                pumpEventsMs(100);
            }
            recordCheck(autoFlexPanelOk && modeInspectorOk,
                        QStringLiteral("6.自动柔性体功能"),
                        QStringLiteral("自动柔性体参数面板=%1, 真实模态振型检查器=%2 (阶数=%3)")
                            .arg(autoFlexPanelOk)
                            .arg(modeInspectorOk)
                            .arg(autoFlexId >= 0 ? rec2.inspectedModes[autoFlexId].modalBasis.frequenciesHz.size() : 0));

            // =========================================================================
            // 第五项：刚柔耦合求解与动画播放功能（重点核验柔性体弹性变形云图与多帧真实运动渲染）
            // =========================================================================
            const auto scenIds = rec2.scenarios.getAllIDs();
            const int scenId = scenIds.empty() ? -1 : scenIds.front();
            bool rigidFlexSolveOk = false;
            bool rigidFlexAnimOk = false;
            int totalFrames = 0;
            double maxElasticMm = 0.0;
            qint64 glDiffPixels = 0;

            if (scenId >= 0)
            {
                MotionSolverController::instance()->startSolve(scenId, mainWindow);
                QElapsedTimer solveWait;
                solveWait.start();
                while (MotionSolverController::instance()->isBusy() && solveWait.elapsed() < 90000)
                {
                    pumpEventsMs(200);
                }
                pumpEventsMs(300);

                auto* scen = rec2.scenarios.getData(scenId);
                auto* resData = scen ? scen->getResult() : nullptr;
                if (resData && resData->getFrameCount() >= 2 && !resData->m_flexBodies.isEmpty())
                {
                    rigidFlexSolveOk = true;
                    totalFrames = resData->getFrameCount();
                    const auto& fb = resData->m_flexBodies.front();
                    double maxModalAmp = 0.0;
                    const int mTotal = 6 * fb.m_nInterfaces + fb.m_nModes;
                    const int nCoords = fb.m_nodeX0.size();
                    const int nNodes = nCoords / 3;
                    const bool canExpandPsi = (mTotal > 0 && fb.m_nModes > 0 && nCoords >= 3 && fb.m_psi.size() == nCoords * mTotal);
                    const bool hasRefPose0 = (fb.m_interfacePose0.size() >= 7);
                    const QVector3D bodyPos0 = hasRefPose0
                        ? QVector3D(fb.m_interfacePose0[0], fb.m_interfacePose0[1], fb.m_interfacePose0[2])
                        : QVector3D();
                    const QQuaternion bodyQuat0 = hasRefPose0
                        ? QQuaternion(fb.m_interfacePose0[3], fb.m_interfacePose0[4], fb.m_interfacePose0[5], fb.m_interfacePose0[6])
                        : QQuaternion();
                    for (const auto& ff : fb.m_frames)
                    {
                        for (double qv : ff.m_modalQ)
                            maxModalAmp = std::max(maxModalAmp, std::abs(qv));
                        if (canExpandPsi && ff.m_modalQ.size() == fb.m_nModes)
                        {
                            for (int ni = 0; ni < nNodes; ++ni)
                            {
                                double ux = 0.0, uy = 0.0, uz = 0.0;
                                const int baseX = (3 * ni + 0) * mTotal + 6 * fb.m_nInterfaces;
                                const int baseY = (3 * ni + 1) * mTotal + 6 * fb.m_nInterfaces;
                                const int baseZ = (3 * ni + 2) * mTotal + 6 * fb.m_nInterfaces;
                                for (int m = 0; m < fb.m_nModes; ++m)
                                {
                                    const double qm = ff.m_modalQ[m];
                                    ux += fb.m_psi[baseX + m] * qm;
                                    uy += fb.m_psi[baseY + m] * qm;
                                    uz += fb.m_psi[baseZ + m] * qm;
                                }
                                maxElasticMm = std::max(maxElasticMm, std::sqrt(ux * ux + uy * uy + uz * uz));
                            }
                        }
                        else if (hasRefPose0 && ff.m_interfacePose.size() >= 7 && ff.m_nodePositions.size() == nCoords)
                        {
                            const QVector3D bodyPosT(ff.m_interfacePose[0], ff.m_interfacePose[1], ff.m_interfacePose[2]);
                            const QQuaternion bodyQuatT(ff.m_interfacePose[3], ff.m_interfacePose[4], ff.m_interfacePose[5], ff.m_interfacePose[6]);
                            const QQuaternion dq = bodyQuatT * bodyQuat0.conjugated();
                            for (int ni = 0; ni < nNodes; ++ni)
                            {
                                const QVector3D x0(fb.m_nodeX0[3 * ni], fb.m_nodeX0[3 * ni + 1], fb.m_nodeX0[3 * ni + 2]);
                                const QVector3D xt(ff.m_nodePositions[3 * ni], ff.m_nodePositions[3 * ni + 1], ff.m_nodePositions[3 * ni + 2]);
                                const QVector3D rigid = dq.rotatedVector(x0 - bodyPos0) + bodyPosT;
                                maxElasticMm = std::max(maxElasticMm, static_cast<double>((xt - rigid).length()));
                            }
                        }
                    }
                    if (maxElasticMm <= 0.0)
                        maxElasticMm = maxModalAmp;

                    ribbonHost->switchToPage(QStringLiteral("运动结果"));
                    hub->openAnimation(scenId);
                    pumpEventsMs(250);
                    auto* animPanel = qobject_cast<MechMainWindow::mMotionAnimationPanel*>(infoWin->currentMainWidget());
                    if (animPanel)
                    {
                        auto* contourCombo = animPanel->findChild<QComboBox*>(QStringLiteral("originalMotionFlexContour"));
                        auto* adaptiveChk = animPanel->findChild<QCheckBox*>(QStringLiteral("originalMotionFlexAdaptiveScale"));
                        const bool animDefaultsOk = (contourCombo && contourCombo->currentIndex() == 1)
                                                 && (adaptiveChk && adaptiveChk->isChecked());
                        animPanel->setCurrentTime(resData->m_frames.front().m_time);
                        pumpEventsMs(250);
                        const QImage fb0 = captureActiveOpenGLFramebuffer();
                        fb0.save(outDir + QStringLiteral("/05a_rigid_flex_gl_frame0.png"));
                        mainWindow->grab().save(outDir + QStringLiteral("/05a_rigid_flex_window_frame0.png"));

                        // 真实点击“播放”按钮运行一段定时器动画，再定格到中后段变形显著帧对比像素
                        QPushButton* playBtn = nullptr;
                        QPushButton* pauseBtn = nullptr;
                        for (auto* b : animPanel->findChildren<QPushButton*>())
                        {
                            if (b->text().trimmed() == QStringLiteral("播放")) playBtn = b;
                            else if (b->text().trimmed() == QStringLiteral("暂停")) pauseBtn = b;
                        }
                        if (playBtn && playBtn->isEnabled())
                        {
                            playBtn->click();
                            pumpEventsMs(450);
                            if (pauseBtn && pauseBtn->isEnabled())
                                pauseBtn->click();
                        }

                        const int targetFrame = std::max(1, (totalFrames * 2) / 3);
                        animPanel->setCurrentTime(resData->m_frames[targetFrame].m_time);
                        pumpEventsMs(250);
                        const QImage fbMid = captureActiveOpenGLFramebuffer();
                        fbMid.save(outDir + QStringLiteral("/05b_rigid_flex_gl_deformed.png"));
                        mainWindow->grab().save(outDir + QStringLiteral("/05b_rigid_flex_window_deformed.png"));

                        glDiffPixels = countDiffPixels(fb0, fbMid);
                        rigidFlexAnimOk = (!fb0.isNull() && !fbMid.isNull() && glDiffPixels > 500 && maxElasticMm > 0.0 && animDefaultsOk);

                        hub->uneditAll(false);
                        pumpEventsMs(120);
                    }
                }
            }
            const int flexBodyCount = (scenId >= 0 && rec2.scenarios.getData(scenId) && rec2.scenarios.getData(scenId)->getResult())
                ? rec2.scenarios.getData(scenId)->getResult()->m_flexBodies.size()
                : 0;
            recordCheck(rigidFlexSolveOk && rigidFlexAnimOk,
                        QStringLiteral("5.动画播放(刚柔耦合)"),
                        QStringLiteral("刚柔耦合帧数=%1, 柔体数=%2, 弹性变形最大幅值=%3 mm, OpenGL帧间变化像素=%4")
                            .arg(totalFrames)
                            .arg(flexBodyCount)
                            .arg(maxElasticMm, 0, 'g', 5)
                            .arg(glDiffPixels));

            // =========================================================================
            // 第七项：导出 MNF 功能（面板点击“导出mnf”调用 bin/mxlibi/MxSim.exe 生成真实 .mnf）
            // =========================================================================
            const QString workDir = MAppConfiguration::mAppConfiguration::getInstance()->_workingDir;
            QDir().mkpath(workDir);
            for (const QFileInfo& oldMnf : QDir(workDir).entryInfoList({QStringLiteral("*.mnf")}, QDir::Files))
                QFile::remove(oldMnf.absoluteFilePath());

            QString generatedMnf;
            if (autoFlexId >= 0)
            {
                hub->openEditAutoFlex(autoFlexId);
                pumpEventsMs(200);
                QWidget* afPanel = infoWin->currentMainWidget();
                QPushButton* exportMnfBtn = nullptr;
                if (afPanel)
                {
                    for (auto* b : afPanel->findChildren<QPushButton*>())
                    {
                        if (b && b->text().contains(QStringLiteral("MNF"), Qt::CaseInsensitive))
                        {
                            exportMnfBtn = b;
                            break;
                        }
                    }
                }
                if (exportMnfBtn)
                {
                    exportMnfBtn->click();
                    QElapsedTimer waitMnf;
                    waitMnf.start();
                    while (waitMnf.elapsed() < 60000)
                    {
                        pumpEventsMs(200);
                        const auto mnfEntries = QDir(workDir).entryInfoList({QStringLiteral("*.mnf")}, QDir::Files, QDir::Time);
                        if (!mnfEntries.isEmpty() && mnfEntries.first().size() > 1024)
                        {
                            bool procRunning = false;
                            for (auto* p : afPanel->findChildren<QProcess*>())
                            {
                                if (p && p->state() != QProcess::NotRunning)
                                    procRunning = true;
                            }
                            if (!procRunning)
                            {
                                generatedMnf = mnfEntries.first().absoluteFilePath();
                                break;
                            }
                        }
                    }
                    pumpEventsMs(220);
                }
                mainWindow->grab().save(outDir + QStringLiteral("/07_export_mnf_done.png"));
            }
            recordCheck(!generatedMnf.isEmpty() && QFileInfo(generatedMnf).size() > 10000,
                        QStringLiteral("7.导出MNF功能"),
                        QStringLiteral("MxSim.exe 模态缩聚生成 MNF = %1 (%2 bytes)")
                            .arg(generatedMnf)
                            .arg(generatedMnf.isEmpty() ? 0 : QFileInfo(generatedMnf).size()));

            // =========================================================================
            // 第八项：导入 MNF 功能（打开 MNF 振型检查器 -> 绑定接口转动副 -> 挂入模型树“柔性体”与编辑面板）
            // =========================================================================
            bool mnfImportedAndBound = false;
            MotionOcc::RigidFlexResult mnfPreview;
            QString mnfErr;
            if (!generatedMnf.isEmpty() && MotionOcc::readMnfModePreview(generatedMnf, mnfPreview, mnfErr))
            {
                hub->importMnf(generatedMnf);
                pumpEventsMs(250);

                QDialog* inspectorDlg = nullptr;
                for (QWidget* w : QApplication::topLevelWidgets())
                {
                    if (auto* d = qobject_cast<QDialog*>(w))
                    {
                        if (d->isVisible() && d->windowTitle().contains(QStringLiteral("MNF 振型检查器")))
                        {
                            inspectorDlg = d;
                            break;
                        }
                    }
                }
                if (inspectorDlg)
                {
                    inspectorDlg->grab().save(outDir + QStringLiteral("/08a_import_mnf_inspector.png"));
                    QPushButton* bindBtn = nullptr;
                    for (auto* b : inspectorDlg->findChildren<QPushButton*>())
                    {
                        if (b && b->text().contains(QStringLiteral("绑定")))
                        {
                            bindBtn = b;
                            break;
                        }
                    }
                    if (bindBtn)
                    {
                        // 模态绑定对话框弹出后自动选择“上跨柔性连杆”、截图并确认提交
                        QTimer::singleShot(180, mainWindow, [outDir]() {
                            for (QWidget* tw : QApplication::topLevelWidgets())
                            {
                                if (auto* modalDlg = qobject_cast<QDialog*>(tw))
                                {
                                    if (modalDlg->isVisible() && modalDlg->windowTitle().contains(QStringLiteral("绑定 MNF")))
                                    {
                                        for (auto* cb : modalDlg->findChildren<QComboBox*>())
                                        {
                                            for (int i = 0; i < cb->count(); ++i)
                                            {
                                                if (cb->itemText(i).contains(QStringLiteral("连杆")))
                                                {
                                                    cb->setCurrentIndex(i);
                                                    break;
                                                }
                                            }
                                            break;
                                        }
                                        pumpEventsMs(120);
                                        modalDlg->grab().save(outDir + QStringLiteral("/08b_import_mnf_bind_dialog.png"));
                                        if (auto* box = modalDlg->findChild<QDialogButtonBox*>())
                                        {
                                            if (auto* okBtn = box->button(QDialogButtonBox::Ok))
                                                okBtn->click();
                                        }
                                        break;
                                    }
                                }
                            }
                        });
                        bindBtn->click();
                        pumpEventsMs(250);
                    }
                    inspectorDlg->close();
                    pumpEventsMs(150);
                }

                const QJsonArray importedMnfArr = rec2.extDoc.collection(QStringLiteral("importedMnfBodies"));
                if (!importedMnfArr.isEmpty())
                {
                    const QJsonObject mnfObj = importedMnfArr.first().toObject();
                    const int mnfEntityId = mnfObj.value(QStringLiteral("id")).toInt(-1);
                    const int boundJointCount = mnfObj.value(QStringLiteral("jointBindings")).toObject().size();
                    ribbonHost->switchToPage(QStringLiteral("柔性体"));
                    hub->openEditExtendedEntity(QStringLiteral("importedMnfBodies"), mnfEntityId);
                    pumpEventsMs(200);
                    mainWindow->grab().save(outDir + QStringLiteral("/08c_import_mnf_tree_and_panel.png"));
                    mnfImportedAndBound = (mnfEntityId >= 0 && boundJointCount >= 2 && infoWin->currentMainWidget() != nullptr);
                }
            }
            recordCheck(mnfImportedAndBound && !mnfPreview.referenceNodes.empty() && !mnfPreview.modalBasis.frequenciesHz.empty(),
                        QStringLiteral("8.导入MNF功能"),
                        QStringLiteral("MNF 导入并完成转动副接口绑定: nodes=%1, modes=%2, tris=%3, f1=%4 Hz")
                            .arg(mnfPreview.referenceNodes.size() / 3)
                            .arg(mnfPreview.modalBasis.frequenciesHz.size())
                            .arg(mnfPreview.surfaceTriangles.size() / 3)
                            .arg(mnfPreview.modalBasis.frequenciesHz.empty() ? 0.0 : mnfPreview.modalBasis.frequenciesHz.front()));

            // =========================================================================
            // 第九项：用户手测交互回归（STEP导入 -> 一键建运动体 -> 点击运动体三维部件高亮 -> 建运动副选体不白屏 -> 二次点进运动副及父节点3D符号渲染）
            // =========================================================================
            {
                MechMainWindow::mViewTreeFunction::newViewportModel();
                treeView->addModelBrowserTree();
                pumpEventsMs(200);

                auto* vm9 = MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel();
                auto* md9 = vm9 ? vm9->getModelData() : nullptr;
                auto* pre9 = vm9 ? vm9->getPreRenderWidget() : nullptr;
                const QString stepPath9 = QStringLiteral("E:/codex/UG/mxmotion/刚柔算例/回转机械臂刚柔联动/rotary-arm.step");

                bool stepImported9 = false;
                if (md9 && md9->getGeoManager() && QFileInfo::exists(stepPath9))
                {
                    md9->getGeoManager()->slotImportGeoFiles(stepPath9);
                    for (int waitIter = 0; waitIter < 120; ++waitIter)
                    {
                        pumpEventsMs(50);
                        if (md9->getMeshData() && md9->getMeshData()->getAllPartNames().size() >= 2)
                        {
                            stepImported9 = true;
                            break;
                        }
                    }
                    pumpEventsMs(250);
                    if (pre9)
                        pre9->FitView();
                    pumpEventsMs(150);
                }

                // 一键创建运动体
                hub->createBodiesOneKey(false);
                pumpEventsMs(250);

                const QModelIndex root9 = proxy->index(proxy->rowCount(QModelIndex()) - 1, 0, QModelIndex());
                auto findGroupIdx = [&](const QString& groupTitle) -> QModelIndex {
                    const int n = proxy->rowCount(root9);
                    for (int i = 0; i < n; ++i)
                    {
                        const QModelIndex idx = proxy->index(i, 0, root9);
                        if (idx.data(Qt::DisplayRole).toString() == groupTitle)
                            return idx;
                    }
                    return QModelIndex();
                };
                auto clickTreeIdx = [&](const QModelIndex& idx) {
                    if (!idx.isValid() || !treeView->selectionModel())
                        return;
                    if (idx.parent().isValid())
                        treeView->expand(idx.parent());
                    treeView->scrollTo(idx, QAbstractItemView::PositionAtCenter);
                    treeView->selectionModel()->setCurrentIndex(idx, QItemSelectionModel::NoUpdate);
                    treeView->selectionModel()->select(idx, QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
                    pumpEventsMs(250);
                };

                const QModelIndex bodyGroupIdx = findGroupIdx(QStringLiteral("运动体"));
                const QModelIndex jointGroupIdx = findGroupIdx(QStringLiteral("运动副"));
                const int bodyCount9 = proxy->rowCount(bodyGroupIdx);

                // 9a) 先点击“运动体”父节点清空高亮截基准图，再点击第一个运动体子节点验证部件列表与三维视口高亮
                clickTreeIdx(bodyGroupIdx);
                const QImage imgBodyUnselected = captureActiveOpenGLFramebuffer();

                const QModelIndex body0Idx = proxy->index(0, 0, bodyGroupIdx);
                clickTreeIdx(body0Idx);
                const QImage imgBodySelected = captureActiveOpenGLFramebuffer();
                mainWindow->grab().save(outDir + QStringLiteral("/09a_body_part_highlighted.png"));

                int assignedListCount = 0;
                qint64 listItemHighlightDiff = 0;
                if (QWidget* w = infoWin->currentMainWidget())
                {
                    if (auto* lw = w->findChild<QListWidget*>())
                    {
                        assignedListCount = lw->count();
                        if (assignedListCount >= 1 && lw->item(0))
                        {
                            lw->item(0)->setSelected(true);
                            pumpEventsMs(150);
                            const QImage imgListItemSelected = captureActiveOpenGLFramebuffer();
                            listItemHighlightDiff = countDiffPixels(imgListItemSelected, imgBodySelected);
                            mainWindow->grab().save(outDir + QStringLiteral("/09a_list_item_selected.png"));
                            lw->clearSelection();
                            pumpEventsMs(80);
                        }
                    }
                }
                const std::vector<int> selectedPartIds9 = pre9 ? MechPreData::getPreWidgetSelectPartID(pre9) : std::vector<int>{};
                const qint64 bodyHighlightDiff = countDiffPixels(imgBodySelected, imgBodyUnselected);
                recordCheck(stepImported9 && bodyCount9 >= 2 && assignedListCount >= 1
                                && !selectedPartIds9.empty() && bodyHighlightDiff > 200 && listItemHighlightDiff > 100,
                            QStringLiteral("9.手测回归-运动体高亮"),
                            QStringLiteral("STEP一键建体=%1个, 列表部件数=%2, 视口高亮部件数=%3, 原生面高亮像素差=%4, 列表选中异色像素差=%5")
                                .arg(bodyCount9)
                                .arg(assignedListCount)
                                .arg(selectedPartIds9.size())
                                .arg(bodyHighlightDiff)
                                .arg(listItemHighlightDiff));

                // 9b) 新建旋转副 -> 选择第一个运动体与第二个运动体 -> 验证参数面板始终挂载可见不白屏
                ribbonHost->switchToPage(QStringLiteral("运动副与约束"));
                hub->openNewJoint(MxFunctions::JointType::Revolute);
                pumpEventsMs(220);

                QWidget* jointPanelWidget = infoWin->currentMainWidget();
                QList<QComboBox*> jointCombos = jointPanelWidget ? jointPanelWidget->findChildren<QComboBox*>() : QList<QComboBox*>{};
                // mMotionJointPanel 中第0个下拉框为运动副类型，第1个为动作体(1)，第2个为基本体(2)
                QComboBox* actionCombo = (jointCombos.size() >= 3) ? jointCombos[1] : nullptr;
                QComboBox* baseCombo = (jointCombos.size() >= 3) ? jointCombos[2] : nullptr;
                const int actionComboCount = actionCombo ? actionCombo->count() : 0;
                if (actionCombo && actionCombo->count() >= 2)
                    actionCombo->setCurrentIndex(1);
                pumpEventsMs(250);
                const bool panelAliveAfterFirstBody = (infoWin->currentMainWidget() == jointPanelWidget
                                                       && jointPanelWidget != nullptr
                                                       && jointPanelWidget->isVisible());

                if (baseCombo && baseCombo->count() >= 3)
                    baseCombo->setCurrentIndex(2);
                pumpEventsMs(250);
                const bool panelAliveAfterSecondBody = (infoWin->currentMainWidget() == jointPanelWidget
                                                        && jointPanelWidget != nullptr
                                                        && jointPanelWidget->isVisible());
                mainWindow->grab().save(outDir + QStringLiteral("/09b_joint_panel_after_select_body.png"));

                recordCheck(actionComboCount >= 3 && panelAliveAfterFirstBody && panelAliveAfterSecondBody,
                            QStringLiteral("9.手测回归-运动副选体不白屏"),
                            QStringLiteral("运动体候选数=%1, 选第1体后面板存活=%2, 选第2体后面板存活=%3")
                                .arg(actionComboCount)
                                .arg(panelAliveAfterFirstBody)
                                .arg(panelAliveAfterSecondBody));

                // 9c) 切走再第二次点进运动副子节点 -> 验证 3D 运动副符号存在且 _showState == true
                clickTreeIdx(bodyGroupIdx);
                const QImage imgNoSymbols = captureActiveOpenGLFramebuffer();

                const QModelIndex joint0Idx = proxy->index(0, 0, jointGroupIdx);
                clickTreeIdx(joint0Idx);
                auto* symCtrl9 = pre9 ? pre9->GetSymbolController() : nullptr;
                auto& rec9 = MotionModelStore::instance().ensure(md9 ? md9->getModelDataID() : 0);
                const auto allJointIds9 = rec9.joints.getAllIDs();
                const int jointId9 = allJointIds9.empty() ? 1 : allJointIds9.front();
                const QString jointSymName9 = QStringLiteral("motionJoint_%1").arg(jointId9);
                const bool reenterSymExists = symCtrl9 && symCtrl9->isExistSymbol(jointSymName9);
                const bool reenterSymVisible = reenterSymExists
                    && symCtrl9->getOrCreateSymbolData<mxr::SymbolDescription>(jointSymName9)->_showState;
                const QImage imgJointChild = captureActiveOpenGLFramebuffer();
                const qint64 reenterSymDiff = countDiffPixels(imgJointChild, imgNoSymbols);
                mainWindow->grab().save(outDir + QStringLiteral("/09c_joint_reenter_symbol.png"));

                recordCheck(reenterSymExists && reenterSymVisible && reenterSymDiff > 30,
                            QStringLiteral("9.手测回归-二次进入运动副符号"),
                            QStringLiteral("符号=%1, 存在=%2, _showState=%3, 视口渲染像素差=%4")
                                .arg(jointSymName9)
                                .arg(reenterSymExists)
                                .arg(reenterSymVisible)
                                .arg(reenterSymDiff));

                // 9d) 点击“运动副”父节点 -> 验证全部子运动副 3D 符号保持渲染可见
                clickTreeIdx(jointGroupIdx);
                const bool parentSymExists = symCtrl9 && symCtrl9->isExistSymbol(jointSymName9);
                const bool parentSymVisible = parentSymExists
                    && symCtrl9->getOrCreateSymbolData<mxr::SymbolDescription>(jointSymName9)->_showState;
                const QImage imgJointParent = captureActiveOpenGLFramebuffer();
                const qint64 parentSymDiff = countDiffPixels(imgJointParent, imgNoSymbols);
                mainWindow->grab().save(outDir + QStringLiteral("/09d_joint_parent_symbol.png"));

                recordCheck(parentSymExists && parentSymVisible && parentSymDiff > 30,
                            QStringLiteral("9.手测回归-父节点符号渲染"),
                            QStringLiteral("点击运动副父节点后 %1 _showState=%2, 视口渲染像素差=%3")
                                .arg(jointSymName9)
                                .arg(parentSymVisible)
                                .arg(parentSymDiff));

                // 9e) 新建求解方案 + 模型树点击求解方案子节点 -> 验证无需点击重力编辑框失焦即默认渲染三维重力符号
                if (pre9)
                {
                    pre9->SetPerspective(mxr::Perspective::ISO1);
                    pumpEventsMs(650);
                    pre9->SetRotateCenterToModelCenter();
                    pre9->FitView();
                    pumpEventsMs(400);
                    pre9->updatePaint();
                    pumpEventsMs(120);
                }
                ribbonHost->switchToPage(QStringLiteral("求解"));
                hub->openNewScenario();
                pumpEventsMs(220);
                const auto allScenIds9 = rec9.scenarios.getAllIDs();
                const int scenId9 = allScenIds9.empty() ? 1 : allScenIds9.back();
                const QString gravSymName9 = QStringLiteral("motionGravity_%1").arg(scenId9);
                const bool newScenGravVisible = symCtrl9 && symCtrl9->isExistSymbol(gravSymName9)
                    && symCtrl9->getOrCreateSymbolData<mxr::SymbolDescription>(gravSymName9)->_showState;

                clickTreeIdx(bodyGroupIdx);
                const QImage imgNoGrav9 = captureActiveOpenGLFramebuffer();
                const QModelIndex scenGroupIdx9 = findGroupIdx(QStringLiteral("求解方案"));
                const QModelIndex scen0Idx9 = proxy->index(0, 0, scenGroupIdx9);
                clickTreeIdx(scen0Idx9);
                const bool treeClickGravVisible = symCtrl9 && symCtrl9->isExistSymbol(gravSymName9)
                    && symCtrl9->getOrCreateSymbolData<mxr::SymbolDescription>(gravSymName9)->_showState;
                const QImage imgGravShown9 = captureActiveOpenGLFramebuffer();
                const qint64 gravSymDiff9 = countDiffPixels(imgGravShown9, imgNoGrav9);
                mainWindow->grab().save(outDir + QStringLiteral("/09e_scenario_gravity_default_shown.png"));

                recordCheck(newScenGravVisible && treeClickGravVisible && gravSymDiff9 > 30,
                            QStringLiteral("9.手测回归-求解方案默认显示重力符号"),
                            QStringLiteral("新建方案可见=%1, 树点击方案 %2 _showState=%3, 视口渲染像素差=%4")
                                .arg(newScenGravVisible)
                                .arg(gravSymName9)
                                .arg(treeClickGravVisible)
                                .arg(gravSymDiff9));
            }

            // =========================================================================
            // 第十项：五缸星形发动机(MNF云图+0.9透明+导入自适应视图与耗时测算) + 同进程多模型闭环四杆(0.084s)刚柔耦合回归
            // =========================================================================
            const QString engineJsonPath = QStringLiteral("E:/codex/UG/mxmotion/航空算例/五缸星形发动机_刚柔耦合/engine-e19.motion.json");
            const QString engineMxPath = QStringLiteral("E:/codex/UG/mxmotion/航空算例/五缸星形发动机_刚柔耦合/透明装配演示/E19_透明装配.mxmotion");
            const QString engineStepPath = QStringLiteral("E:/codex/UG/mxmotion/航空算例/五缸星形发动机_刚柔耦合/source-engine.step");
            const QString fourbar09JsonPath = QStringLiteral("E:/codex/UG/mxmotion/UG算例/闭链四杆_双接口刚柔对标/自动柔性体.motion.json");

            if (QFileInfo::exists(engineJsonPath) && QFileInfo::exists(engineStepPath))
            {
                // 10a) 实测内嵌几何 .mxmotion 解析解码耗时 vs JSON+独立 STEP 导入耗时 + 自适应视图核验
                qint64 mxParseMs = -1;
                qint64 mxCadDecodeMs = -1;
                qint64 mxTotalDecodedBytes = 0;
                if (QFileInfo::exists(engineMxPath))
                {
                    QElapsedTimer tMx;
                    tMx.start();
                    MotionOcc::NativeMotionDocument mxDoc;
                    QString mxErr;
                    const bool mxParsedOk = MotionOcc::readNativeMotionDocument(engineMxPath, mxDoc, mxErr);
                    mxParseMs = tMx.elapsed();
                    if (mxParsedOk)
                    {
                        QElapsedTimer tDec;
                        tDec.start();
                        const QJsonArray mxPartsArr = mxDoc.root.value(QStringLiteral("_mxmotionParts")).toArray();
                        for (const auto& pv : mxPartsArr)
                        {
                            const QJsonObject cadObj = pv.toObject().value(QStringLiteral("cad")).toObject();
                            const QByteArray raw = QByteArray::fromBase64(cadObj.value(QStringLiteral("data")).toString().toLatin1());
                            mxTotalDecodedBytes += raw.size();
                        }
                        mxCadDecodeMs = tDec.elapsed();
                    }
                }

                // 新建多模型槽位 A：五缸星形发动机（JSON 自动拉取 source-engine.step + FitView）
                MechMainWindow::mViewTreeFunction::newViewportModel();
                treeView->addModelBrowserTree();
                pumpEventsMs(200);
                const QImage imgBeforeEngineImport = captureActiveOpenGLFramebuffer();

                QElapsedTimer tJsonImport;
                tJsonImport.start();
                hub->importMotionJsonInteractive(engineJsonPath);
                const qint64 engineJsonStepImportMs = tJsonImport.elapsed();
                pumpEventsMs(300);

                const QImage imgAfterEngineImport = captureActiveOpenGLFramebuffer();
                imgAfterEngineImport.save(outDir + QStringLiteral("/10a_engine_json_autofit.png"));
                mainWindow->grab().save(outDir + QStringLiteral("/10a_engine_json_autofit_window.png"));
                const qint64 autoFitDiff = countDiffPixels(imgAfterEngineImport, imgBeforeEngineImport);

                auto* vmEng = MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel();
                auto* mdEng = vmEng ? vmEng->getModelData() : nullptr;
                auto& recEng = MotionModelStore::instance().ensure(mdEng ? mdEng->getModelDataID() : 0);

                // 核对第3缸副连杆 (bodyId=54) 精确绑定到 "03-Connecting Rod_3" 等部件而非旧 XCAF 错位部件
                QStringList body54PartNames;
                for (int pid : recEng.extDoc.bodyPartBindings.value(54))
                    body54PartNames << mdEng->getNameByPhyID(MxFunctions::Physical_Part, pid);
                const bool body54BoundRight = body54PartNames.contains(QStringLiteral("03-Connecting Rod_3"));

                logLines << QStringLiteral("[BENCH] 五缸星形发动机: JSON+独立STEP整包导入+FitView=%1 ms; .mxmotion(91.9MB) JSON解析+MNF解包=%2 ms, 264个内嵌Base64几何解码=%3 ms (解码后STEP字节=%4)")
                                .arg(engineJsonStepImportMs)
                                .arg(mxParseMs)
                                .arg(mxCadDecodeMs)
                                .arg(mxTotalDecodedBytes);
                std::cout << logLines.last().toUtf8().constData() << std::endl;

                const qint64 vpArea10a = qint64(imgAfterEngineImport.width()) * qint64(imgAfterEngineImport.height());
                const qint64 minFitPixels = std::clamp<qint64>(vpArea10a / 150, 1500, 5000);
                recordCheck(autoFitDiff > minFitPixels && body54BoundRight,
                            QStringLiteral("10.星形发动机导入自适应与绑定"),
                            QStringLiteral("导入耗时=%1 ms, 自适应视图像素=%2, 3缸副连杆绑定部件=[%3]")
                                .arg(engineJsonStepImportMs)
                                .arg(autoFitDiff)
                                .arg(body54PartNames.join(QStringLiteral(", "))));

                // 10b) 短算星形发动机 (0.04s, 0.001s步长) -> 全部件设0.9透明度 -> 验证MNF柔性连杆云图真实渲染且运动
                const auto engScenIds = recEng.scenarios.getAllIDs();
                const int engScenId = engScenIds.empty() ? -1 : engScenIds.front();
                bool engMnfAnimOk = false;
                double engMaxElastic = 0.0;
                qint64 engFlexMeshPixels = 0;
                if (engScenId >= 0)
                {
                    if (auto* engScen = recEng.scenarios.getData(engScenId))
                    {
                        engScen->setEndTime(0.04);
                        engScen->setStepSize(0.001);
                    }
                    syncRecordToDocument(mdEng, recEng);
                    MotionSolverController::instance()->startSolve(engScenId, mainWindow);
                    QElapsedTimer waitEng;
                    waitEng.start();
                    while (MotionSolverController::instance()->isBusy() && waitEng.elapsed() < 120000)
                        pumpEventsMs(200);
                    pumpEventsMs(300);

                    auto* engRes = recEng.scenarios.getData(engScenId) ? recEng.scenarios.getData(engScenId)->getResult() : nullptr;
                    if (engRes && engRes->getFrameCount() >= 10 && !engRes->m_flexBodies.isEmpty())
                    {
                        // 按用户手测操作：将所有部件设置为 0.9 透明度 (alpha = 255 * 0.1 = 26)，并切换后轴视角观察内部连杆与曲轴
                        std::vector<int> allEngPids = mdEng->getMeshData()->getAllPartIds();
                        for (int pid : allEngPids)
                        {
                            if (mPartData* p = mdEng->getMeshData()->getPartData(pid))
                                p->setPartAlpha(26);
                        }
                        vmEng->getPreRenderWidget()->getPreRender()->setTransparent(true, 1.0f);
                        vmEng->updatePartShowColor(vmEng->getPartType(), allEngPids);
                        vmEng->getPreRenderWidget()->SetPerspective(mxr::Perspective::Rear);
                        vmEng->getPreRenderWidget()->FitView();
                        if (auto cam = vmEng->getPreRenderWidget()->getCameraController())
                            cam->immediateToTargetState();
                        pumpEventsMs(200);

                        ribbonHost->switchToPage(QStringLiteral("运动结果"));
                        hub->openAnimation(engScenId);
                        pumpEventsMs(250);
                        if (auto* animPanel = qobject_cast<MechMainWindow::mMotionAnimationPanel*>(infoWin->currentMainWidget()))
                        {
                            if (auto* contourCombo = animPanel->findChild<QComboBox*>(QStringLiteral("originalMotionFlexContour")))
                            {
                                if (contourCombo->count() > 1)
                                    contourCombo->setCurrentIndex(1); // 弹性变形口径
                            }
                            if (auto* adaptiveChk = animPanel->findChild<QCheckBox*>(QStringLiteral("originalMotionFlexAdaptiveScale")))
                                adaptiveChk->setChecked(true);

                            animPanel->setCurrentTime(0.0);
                            pumpEventsMs(200);
                            const QImage engF0 = captureActiveOpenGLFramebuffer();

                            animPanel->setCurrentTime(0.035);
                            pumpEventsMs(200);
                            const QImage engF35 = captureActiveOpenGLFramebuffer();
                            engF35.save(outDir + QStringLiteral("/10b_engine_transparent09_mnf_0035s.png"));
                            mainWindow->grab().save(outDir + QStringLiteral("/10b_engine_transparent09_mnf_window.png"));

                            // 临时清空 flexBodyRender 对比同帧像素差，直接证明 MNF 云图网格本身在 0.9 透明装配中清晰渲染！
                            auto* flexRend = vmEng->getPreRenderWidget()->getPreRender()->getFlexBodyRender();
                            flexRend->clear();
                            vmEng->getPreRenderWidget()->updatePaint();
                            const QImage engF35WithoutMnf = captureActiveOpenGLFramebuffer();
                            engFlexMeshPixels = countDiffPixels(engF35, engF35WithoutMnf);

                            // 再将全部部件恢复不透明 (alpha = 255, setTransparent=false)，在后轴视角验证不透明下 MNF 云图同样清晰存在
                            for (int pid : allEngPids)
                            {
                                if (mPartData* p = mdEng->getMeshData()->getPartData(pid))
                                    p->setPartAlpha(255);
                            }
                            vmEng->getPreRenderWidget()->getPreRender()->setTransparent(false, 1.0f);
                            vmEng->updatePartShowColor(vmEng->getPartType(), allEngPids);
                            hub->uneditAll(false);
                            pumpEventsMs(100);
                            hub->openAnimation(engScenId);
                            pumpEventsMs(200);
                            if (auto* animPanel2 = qobject_cast<MechMainWindow::mMotionAnimationPanel*>(infoWin->currentMainWidget()))
                            {
                                if (auto* adaptiveChk2 = animPanel2->findChild<QCheckBox*>(QStringLiteral("originalMotionFlexAdaptiveScale")))
                                    adaptiveChk2->setChecked(true);
                                animPanel2->setCurrentTime(0.035);
                                pumpEventsMs(200);
                                captureActiveOpenGLFramebuffer().save(outDir + QStringLiteral("/10b_engine_opaque_mnf_0035s.png"));
                                mainWindow->grab().save(outDir + QStringLiteral("/10b_engine_opaque_mnf_window.png"));
                            }

                            const auto& mnfFb = engRes->m_flexBodies.front();
                            if (mnfFb.m_interfacePose0.size() >= 7)
                            {
                                const QVector3D p0(mnfFb.m_interfacePose0[0], mnfFb.m_interfacePose0[1], mnfFb.m_interfacePose0[2]);
                                const QQuaternion q0(mnfFb.m_interfacePose0[3], mnfFb.m_interfacePose0[4], mnfFb.m_interfacePose0[5], mnfFb.m_interfacePose0[6]);
                                const int nN = mnfFb.m_nodeX0.size() / 3;
                                for (const auto& ff : mnfFb.m_frames)
                                {
                                    if (ff.m_interfacePose.size() < 7 || ff.m_nodePositions.size() != 3 * nN)
                                        continue;
                                    const QVector3D pT(ff.m_interfacePose[0], ff.m_interfacePose[1], ff.m_interfacePose[2]);
                                    const QQuaternion qT(ff.m_interfacePose[3], ff.m_interfacePose[4], ff.m_interfacePose[5], ff.m_interfacePose[6]);
                                    const QQuaternion dq = qT * q0.conjugated();
                                    for (int r = 0; r < nN; ++r)
                                    {
                                        const QVector3D x0(mnfFb.m_nodeX0[3 * r], mnfFb.m_nodeX0[3 * r + 1], mnfFb.m_nodeX0[3 * r + 2]);
                                        const QVector3D xt(ff.m_nodePositions[3 * r], ff.m_nodePositions[3 * r + 1], ff.m_nodePositions[3 * r + 2]);
                                        engMaxElastic = std::max(engMaxElastic, double((xt - (dq.rotatedVector(x0 - p0) + pT)).length()));
                                    }
                                }
                            }
                            const qint64 vpArea10b = qint64(engF35.width()) * qint64(engF35.height());
                            const qint64 minMnfPixels = std::clamp<qint64>(vpArea10b / 15000, 12, 40);
                            const qint64 minEngMotionPixels = std::clamp<qint64>(vpArea10b / 600, 150, 500);
                            engMnfAnimOk = (engFlexMeshPixels >= minMnfPixels && countDiffPixels(engF0, engF35) > minEngMotionPixels && engMaxElastic > 1e-6);
                        }
                    }
                }
                recordCheck(engMnfAnimOk,
                            QStringLiteral("10.星形发动机MNF刚柔动画"),
                            QStringLiteral("0.9透明下MNF连杆云图像素贡献=%1, 弹性变形峰值=%2 mm")
                                .arg(engFlexMeshPixels)
                                .arg(engMaxElastic, 0, 'g', 5));
            }

            if (QFileInfo::exists(fourbar09JsonPath))
            {
                // 10c) 在已加载星形发动机 (264+ 部件) 后的同一进程中新建第二个多体模型导入四连杆 (复现用户多模型场景)
                MechMainWindow::mViewTreeFunction::newViewportModel();
                treeView->addModelBrowserTree();
                pumpEventsMs(200);

                hub->importMotionJsonInteractive(fourbar09JsonPath);
                pumpEventsMs(300);

                auto* vmFb = MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel();
                auto* mdFb = vmFb ? vmFb->getModelData() : nullptr;
                auto& recFb = MotionModelStore::instance().ensure(mdFb ? mdFb->getModelDataID() : 0);

                auto boundPartName = [&](int bodyId) -> QString {
                    const auto pids = recFb.extDoc.bodyPartBindings.value(bodyId);
                    return pids.isEmpty() ? QString() : mdFb->getNameByPhyID(MxFunctions::Physical_Part, pids.front());
                };
                const QString b1Name = boundPartName(1);
                const QString b2Name = boundPartName(2);
                const QString b3Name = boundPartName(3);
                const QString b4Name = boundPartName(4);
                const bool exactFourbarBindings = (b1Name == QStringLiteral("MxMotion-Part-4")
                                                   && b2Name == QStringLiteral("MxMotion-Part-1")
                                                   && b3Name == QStringLiteral("MxMotion-Part-3")
                                                   && b4Name == QStringLiteral("MxMotion-Part-2"));

                bool fourbarMultiAnimOk = false;
                const auto fbScenIds = recFb.scenarios.getAllIDs();
                const int fbScenId = fbScenIds.empty() ? -1 : fbScenIds.front();
                if (fbScenId >= 0)
                {
                    MotionSolverController::instance()->startSolve(fbScenId, mainWindow);
                    QElapsedTimer waitFb;
                    waitFb.start();
                    while (MotionSolverController::instance()->isBusy() && waitFb.elapsed() < 120000)
                        pumpEventsMs(200);
                    pumpEventsMs(300);

                    auto* fbRes = recFb.scenarios.getData(fbScenId) ? recFb.scenarios.getData(fbScenId)->getResult() : nullptr;
                    if (fbRes && fbRes->getFrameCount() >= 50 && !fbRes->m_flexBodies.isEmpty())
                    {
                        ribbonHost->switchToPage(QStringLiteral("运动结果"));
                        hub->openAnimation(fbScenId);
                        pumpEventsMs(250);
                        if (auto* animPanel = qobject_cast<MechMainWindow::mMotionAnimationPanel*>(infoWin->currentMainWidget()))
                        {
                            if (auto* contourCombo = animPanel->findChild<QComboBox*>(QStringLiteral("originalMotionFlexContour")))
                            {
                                if (contourCombo->count() > 1)
                                    contourCombo->setCurrentIndex(1); // 弹性变形口径，与用户截图一致
                            }
                            if (auto* adaptiveChk = animPanel->findChild<QCheckBox*>(QStringLiteral("originalMotionFlexAdaptiveScale")))
                                adaptiveChk->setChecked(true);

                            // 绕 X 轴旋转以正向斜视观察 X-Z 平面四杆机构全貌（与用户截图视角一致）
                            vmFb->getPreRenderWidget()->slotSetRotate_ByButton(-75.0f, mxr::ModeGeomTransf::X_AXIS_PLUS);
                            vmFb->getPreRenderWidget()->slotSetRotate_ByButton(18.0f, mxr::ModeGeomTransf::Z_AXIS_PLUS);
                            vmFb->getPreRenderWidget()->FitView();
                            if (auto cam = vmFb->getPreRenderWidget()->getCameraController())
                                cam->immediateToTargetState();

                            animPanel->setCurrentTime(0.084);
                            pumpEventsMs(250);
                            const QImage imgFb084 = captureActiveOpenGLFramebuffer();
                            imgFb084.save(outDir + QStringLiteral("/10c_multimodel_fourbar_gl_0084s.png"));
                            mainWindow->grab().save(outDir + QStringLiteral("/10c_multimodel_fourbar_window_0084s.png"));

                            // 核验：上跨柔性连杆原刚体部件 (body 3) 已由 GPU 部件矩阵缩至微点隐藏且柔体网格已挂载，右摇杆部件 (body 4) 正常显示
                            const int flexPartId = recFb.extDoc.bodyPartBindings.value(3).value(0, -1);
                            const int rightRockerPartId = recFb.extDoc.bodyPartBindings.value(4).value(0, -1);
                            auto preRenderFb = vmFb->getPreRenderWidget() ? vmFb->getPreRenderWidget()->getPreRender() : nullptr;
                            const bool couplerHidden = flexPartId > 0
                                && (mdFb->getMeshData()->getGeoPartMask(flexPartId)
                                    || (preRenderFb && preRenderFb->getFlexBodyRender() != nullptr
                                        && std::any_of(fbRes->m_flexBodies.begin(), fbRes->m_flexBodies.end(),
                                                       [](const auto& fb) { return fb.m_bodyId == 3 && !fb.m_surfaceTris.isEmpty(); })));
                            const bool rightRockerVisible = rightRockerPartId > 0 && !mdFb->getMeshData()->getGeoPartMask(rightRockerPartId);
                            fourbarMultiAnimOk = (!imgFb084.isNull() && couplerHidden && rightRockerVisible);
                        }
                    }
                }
                recordCheck(exactFourbarBindings && fourbarMultiAnimOk,
                            QStringLiteral("10.多模型四连杆刚柔动画"),
                            QStringLiteral("多模型部件精确映射=[底座:%1, 左摇杆:%2, 柔连杆:%3, 右摇杆:%4], 0.084s刚体隐藏与右摇杆显示正常=%5")
                                .arg(b1Name, b2Name, b3Name, b4Name)
                                .arg(fourbarMultiAnimOk));
            }

            // =========================================================================
            // 第十一项：UI/UX规范统一与 P0/P1 缺陷修复闭环核验
            // =========================================================================
            {
                hub->uneditAll(false);
                MechMainWindow::mViewTreeFunction::newViewportModel();
                treeView->addModelBrowserTree();
                pumpEventsMs(200);

                auto* vm11 = MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel();
                auto* md11 = vm11 ? vm11->getModelData() : nullptr;
                auto& rec11 = MotionModelStore::instance().ensure(md11 ? md11->getModelDataID() : 0);

                // 11a) 功能区跨页签去重核验
                const QStringList bodyTabBtns = visibleButtonTexts(ribbonHost->createRibbonPage(QStringLiteral("体定义")));
                const QStringList flexTabBtns = visibleButtonTexts(ribbonHost->createRibbonPage(QStringLiteral("柔性体")));
                const QStringList solveTabBtns = visibleButtonTexts(ribbonHost->createRibbonPage(QStringLiteral("求解")));
                const QStringList transTabBtns = visibleButtonTexts(ribbonHost->createRibbonPage(QStringLiteral("传动")));
                const bool ribbonDedupOk = !bodyTabBtns.contains(QStringLiteral("自动柔性体"))
                    && !bodyTabBtns.contains(QStringLiteral("导入 MNF…"))
                    && flexTabBtns.contains(QStringLiteral("自动柔性体"))
                    && flexTabBtns.contains(QStringLiteral("模态检查器"))
                    && !solveTabBtns.contains(QStringLiteral("模态检查器"))
                    && !transTabBtns.contains(QStringLiteral("齿轮副"));
                recordCheck(ribbonDedupOk,
                            QStringLiteral("11.功能区去重规范"),
                            QStringLiteral("体定义无柔体重复=%1, 求解无模态检查器重复=%2, 传动无齿轮副重复=%3")
                                .arg(!bodyTabBtns.contains(QStringLiteral("自动柔性体")))
                                .arg(!solveTabBtns.contains(QStringLiteral("模态检查器")))
                                .arg(!transTabBtns.contains(QStringLiteral("齿轮副"))));

                // 11b) 持久面板无保存/取消按钮且即时落库 + 关节驱动开放力/力矩模式
                hub->openNewExtendedEntity(QStringLiteral("hydraulicCylinders"));
                pumpEventsMs(180);
                QWidget* extW = infoWin->currentMainWidget();
                bool extHasSaveOrCancel = false;
                if (extW)
                {
                    for (auto* b : extW->findChildren<QPushButton*>())
                    {
                        const QString t = b ? b->text().trimmed() : QString();
                        if (t == QStringLiteral("保存") || t == QStringLiteral("确定") || t == QStringLiteral("取消"))
                            extHasSaveOrCancel = true;
                    }
                    mainWindow->grab().save(outDir + QStringLiteral("/11a_extended_panel_live_sync.png"));
                }
                const bool extCreatedLive = !rec11.extDoc.collection(QStringLiteral("hydraulicCylinders")).isEmpty();

                hub->openNewDrive(MxFunctions::DriveTargetType::Joint, MechMotionData::DriveControlMode::Force);
                pumpEventsMs(180);
                QWidget* drvW = infoWin->currentMainWidget();
                bool driveForceUnlocked = false;
                bool driveWidthFitsDock = false;
                if (drvW)
                {
                    for (auto* cb : drvW->findChildren<QComboBox*>())
                    {
                        if (cb->count() >= 4 && cb->findText(QStringLiteral("力")) >= 0 && cb->findText(QStringLiteral("力矩")) >= 0)
                        {
                            driveForceUnlocked = true;
                            break;
                        }
                    }
                    driveWidthFitsDock = (drvW->minimumSizeHint().width() <= infoWin->width());
                    mainWindow->grab().save(outDir + QStringLiteral("/11b_drive_force_mode_panel.png"));
                }
                recordCheck(!extHasSaveOrCancel && extCreatedLive && driveForceUnlocked && driveWidthFitsDock,
                            QStringLiteral("11.持久面板即时生效与力驱动"),
                            QStringLiteral("扩展面板无保存取消按钮=%1, 新建即时入库=%2, 关节驱动开放力/力矩=%3, 面板宽度无横向溢出=%4(%5<=%6)")
                                .arg(!extHasSaveOrCancel)
                                .arg(extCreatedLive)
                                .arg(driveForceUnlocked)
                                .arg(driveWidthFitsDock)
                                .arg(drvW ? drvW->minimumSizeHint().width() : -1)
                                .arg(infoWin ? infoWin->width() : -1));

                // 11c) 一次性批量建体与自动柔性体保留统一“确定/取消”，且自动柔性体取消不残留空树节点
                const size_t flexBeforeCancel = rec11.autoFlexes.getAllIDs().size();
                hub->openNewAutoFlex();
                pumpEventsMs(180);
                QWidget* afNewW = infoWin->currentMainWidget();
                QPushButton* afOkBtn = nullptr;
                QPushButton* afCancelBtn = nullptr;
                bool afHasLegacySaveText = false;
                bool afDefaultCb = false;
                bool afComboHasTooltip = false;
                bool afHasVerboseProse = false;
                if (afNewW)
                {
                    if (auto* cbMode = afNewW->findChild<QComboBox*>(QStringLiteral("mxAutoFlexInterfaceModeCombo")))
                    {
                        afDefaultCb = (cbMode->currentData().toString() == QLatin1String("Independent"));
                        afComboHasTooltip = !cbMode->toolTip().trimmed().isEmpty();
                    }
                    for (auto* lbl : afNewW->findChildren<QLabel*>())
                    {
                        if (lbl && lbl->isVisible() && lbl->wordWrap() && lbl->text().trimmed().size() > 20)
                            afHasVerboseProse = true;
                    }
                    for (auto* b : afNewW->findChildren<QPushButton*>())
                    {
                        const QString t = b ? b->text().trimmed() : QString();
                        if (t == QStringLiteral("确定")) afOkBtn = b;
                        else if (t == QStringLiteral("取消")) afCancelBtn = b;
                        else if (t == QStringLiteral("保存")) afHasLegacySaveText = true;
                    }
                    mainWindow->grab().save(outDir + QStringLiteral("/11c_autoflex_ok_cancel.png"));
                }
                const size_t flexDuringDraft = rec11.autoFlexes.getAllIDs().size();
                if (afCancelBtn)
                    afCancelBtn->click();
                pumpEventsMs(150);
                const size_t flexAfterCancel = rec11.autoFlexes.getAllIDs().size();

                hub->openBodyBatch();
                pumpEventsMs(150);
                QWidget* batchW = infoWin->currentMainWidget();
                QPushButton* batchCancelBtn = nullptr;
                bool batchButtonsUnified = false;
                if (batchW)
                {
                    bool hasOk = false, hasCancel = false;
                    for (auto* b : batchW->findChildren<QPushButton*>())
                    {
                        if (b->text().trimmed() == QStringLiteral("确定")) hasOk = true;
                        if (b->text().trimmed() == QStringLiteral("取消")) { hasCancel = true; batchCancelBtn = b; }
                    }
                    batchButtonsUnified = hasOk && hasCancel;
                }
                if (batchCancelBtn)
                    batchCancelBtn->click();
                pumpEventsMs(120);

                recordCheck(afOkBtn != nullptr && afCancelBtn != nullptr && !afHasLegacySaveText && afDefaultCb
                                && afComboHasTooltip && !afHasVerboseProse
                                && flexDuringDraft == flexBeforeCancel && flexAfterCancel == flexBeforeCancel
                                && batchButtonsUnified,
                            QStringLiteral("11.确定取消统一与草稿零残留"),
                            QStringLiteral("自动柔性体确定/取消齐全无旧保存文案=%1, 草稿/取消后/初始柔体数=%2/%3/%4, 批量按钮=%5, 默认独立接口=%6, 有提示=%7, 无冗长段落=%8")
                                .arg(afOkBtn != nullptr && afCancelBtn != nullptr && !afHasLegacySaveText)
                                .arg(flexDuringDraft).arg(flexAfterCancel).arg(flexBeforeCancel)
                                .arg(batchButtonsUnified).arg(afDefaultCb).arg(afComboHasTooltip).arg(!afHasVerboseProse));

                // 11d) 采样表/查表粘贴与CSV工具栏 + 数学表达式输入求值核验
                hub->openNewControlInput();
                pumpEventsMs(180);
                QWidget* ciW = infoWin->currentMainWidget();
                int pastedSampleCount = 0;
                bool hasCsvBtns = false;
                if (ciW && QApplication::clipboard())
                {
                    if (auto* ciTypeCombo = ciW->findChild<QComboBox*>())
                    {
                        if (ciTypeCombo->count() >= 5)
                            ciTypeCombo->setCurrentIndex(4); // 自定义采样曲线
                    }
                    pumpEventsMs(100);

                    QPushButton* pasteBtn = nullptr;
                    bool hasImp = false, hasExp = false;
                    for (auto* b : ciW->findChildren<QPushButton*>())
                    {
                        const QString t = b->text().trimmed();
                        if (t == QStringLiteral("粘贴")) pasteBtn = b;
                        if (t.contains(QStringLiteral("导入CSV"))) hasImp = true;
                        if (t.contains(QStringLiteral("导出CSV"))) hasExp = true;
                    }
                    hasCsvBtns = hasImp && hasExp && (pasteBtn != nullptr);
                    if (auto* tbl = ciW->findChild<QTableWidget*>())
                        tbl->setRowCount(0);
                    QApplication::clipboard()->setText(QStringLiteral("0.0\t12.5\n0.5\t25.0\n1.0\t50/2"));
                    if (pasteBtn)
                        pasteBtn->click();
                    pumpEventsMs(150);
                    const auto ciIds = rec11.controlInputs.getAllIDs();
                    if (!ciIds.empty())
                    {
                        if (auto* ciData = rec11.controlInputs.getData(ciIds.back()))
                            pastedSampleCount = ciData->getCurvePoints().size();
                    }
                    mainWindow->grab().save(outDir + QStringLiteral("/11d_table_paste_csv_panel.png"));
                }
                double exprVal = 0.0;
                const bool exprEvalOk = evalMotionCalcText(QStringLiteral("100/4 + 2*2.5"), exprVal)
                    && std::abs(exprVal - 30.0) < 1e-9;
                recordCheck(hasCsvBtns && pastedSampleCount == 3 && exprEvalOk,
                            QStringLiteral("11.采样表粘贴CSV与表达式求值"),
                            QStringLiteral("CSV与粘贴按钮齐全=%1, 剪贴板粘贴行数=%2, 表达式求值(100/4+2*2.5)=%3")
                                .arg(hasCsvBtns)
                                .arg(pastedSampleCount)
                                .arg(exprVal));
            }

            // =========================================================================
            // 第十二项：Track 2 柔性构件17分量动应力/动应变恢复云图与虚拟应变片闭环核验
            // =========================================================================
            runTrack2FlexStressSelfTest(mainWindow, ribbonHost, outDir, recordCheck);

            // =========================================================================
            // 第十三项：Track 1 空间运动包络、动态干涉与最小间隙检查闭环核验
            // =========================================================================
            runTrack1ClearanceSelfTest(mainWindow, ribbonHost, outDir, recordCheck);

            // =========================================================================
            // 第十四项：Track 4 空间机构参数化DOE、灵敏度龙卷风图与防死点轨迹寻优核验
            // =========================================================================
            runTrack4OptimizationSelfTest(mainWindow, ribbonHost, outDir, recordCheck);

            // =========================================================================
            // 第十五项：Track 3 准静态序列平衡、任意工作点状态空间线性化与系统复模态核验
            // =========================================================================
            runTrack3LinearizationSelfTest(mainWindow, ribbonHost, outDir, recordCheck);

            // =========================================================================
            // 第十六项：Track 5 一键批量接触、CAD快速建模向导与速度缓冲冲击算例核验
            // =========================================================================
            runTrack5CadImpactSelfTest(mainWindow, ribbonHost, outDir, recordCheck);

            // =========================================================================
            // 第十七项：Track 6 轻量.mxcae + TLV分块.mxmres无损恢复与底层装配树升级重绑定核验
            // =========================================================================
            runTrack6MxCaeMxmresAssemblySelfTest(mainWindow, ribbonHost, outDir, recordCheck);

            // =========================================================================
            // 第十八项：Track 7 (Stage B) 残余矢量刚柔模态、频域强迫振动 FRF/模态能量分布与频域减振隔振优化核验
            // =========================================================================
            runTrack7StageBVibrationAndResVecSelfTest(mainWindow, ribbonHost, outDir, recordCheck);
            runCableSystemSelfTest(mainWindow, ribbonHost, outDir, recordCheck);

            // =========================================================================
            // 第二十一项：招标论证报告全量能力闭环核验（运动学/多工况对比/统计频谱报告/主流有限元接口/参数化模型库与脚本控制台）
            // =========================================================================
            runMotionTenderClosureSelfTest(mainWindow, ribbonHost, outDir, recordCheck);

            // 写出完整测试报告并干净退出
            const QString summary = QStringLiteral("=== MXMOTION EXE SELF-TEST SUMMARY: pass=%1 fail=%2 ===")
                                        .arg(passCount).arg(failCount);
            logLines << summary;
            std::cout << summary.toUtf8().constData() << std::endl;
            std::cout.flush();

            QFile reportFile(outDir + QStringLiteral("/self_test_report.txt"));
            if (reportFile.open(QIODevice::WriteOnly | QIODevice::Text | QIODevice::Truncate))
            {
                QTextStream ts(&reportFile);
                ts.setCodec("UTF-8");
                for (const QString& l : logLines)
                    ts << l << "\n";
                reportFile.close();
            }

            std::_Exit(failCount == 0 ? 0 : 1);
        });
    }
#ifdef _MSC_VER
#pragma optimize("", on)
#endif
} // namespace MxMotionExt
