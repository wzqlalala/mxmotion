#pragma execution_character_set("utf-8")

#include "MotionModeInspectorDialog.h"
#include "NativeMnfSelection.h"
#include "BaseMotionPrepare.h"
#include "MotionJsonBridge.h"
#include "MotionUiHelpers.h"
#include "MotionWorkbenchSignals.h"
#include "NativeMnfPreview.h"
#include "NativeMotionSolver.h"

#include "mFoldSection.h"
#include "mViewportModelManager.h"
#include "mViewportModel.h"
#include "mGlobalSignals.h"
#include "mGeoEngineData.h"
#include "mGeoEngineHandle.h"
#include "mGeoEngineServices.h"
#include "mMotionAutoFlex.h"
#include "mMotionAutoFlexManager.h"
#include "mMotionBody.h"
#include "mMotionBodyManager.h"
#include "mMotionFlexBridge.h"
#include "mMotionRefMap.h"

#include "motion/core/Frame.h"
#include "motion/utils/Parsermnf.h"

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QDoubleSpinBox>
#include <QElapsedTimer>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QMatrix4x4>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPainter>
#include <QProgressDialog>
#include <QProgressBar>
#include <QPushButton>
#include <QSaveFile>
#include <QSignalBlocker>
#include <QSlider>
#include <QSplitter>
#include <QThread>
#include <QTableWidget>
#include <QTemporaryDir>
#include <QTimer>
#include <QVBoxLayout>
#include <QWheelEvent>

#include <algorithm>
#include <array>
#include <cmath>

namespace MxMotionExt
{
    namespace
    {
        QColor jetColor(double t)
        {
            t = std::clamp(t, 0.0, 1.0);
            const double r = std::clamp(1.5 - std::abs(4.0 * t - 3.0), 0.0, 1.0);
            const double g = std::clamp(1.5 - std::abs(4.0 * t - 2.0), 0.0, 1.0);
            const double b = std::clamp(1.5 - std::abs(4.0 * t - 1.0), 0.0, 1.0);
            return QColor::fromRgbF(r, g, b);
        }

        // 零 OpenCASCADE 依赖的轻量三维正交轨迹球振型云图画布（支持旋转、平移、滚轮缩放、附着点标记与节点拾取）
        class ModeMeshPreviewCanvas final : public QWidget
        {
        public:
            struct MarkerGlyph {
                std::array<double, 3> pos{};
                QColor color;
                QString label;
                int id = -1;
            };

            explicit ModeMeshPreviewCanvas(QWidget* parent = nullptr)
                : QWidget(parent)
            {
                setMinimumSize(420, 320);
                setMouseTracking(true);
            }

            void setMesh(std::vector<double> positions,
                         std::vector<int> surfaceTris,
                         std::vector<double> scalars,
                         std::vector<MarkerGlyph> markers = {})
            {
                m_positions = std::move(positions);
                m_tris = std::move(surfaceTris);
                m_scalars = std::move(scalars);
                m_markers = std::move(markers);
                if (!m_fitted && !m_positions.empty())
                    fitView();
                update();
            }

            void fitView()
            {
                if (m_positions.size() < 3)
                    return;
                std::array<double, 3> lo{m_positions[0], m_positions[1], m_positions[2]};
                std::array<double, 3> hi = lo;
                for (std::size_t i = 0; i + 2 < m_positions.size(); i += 3) {
                    for (int d = 0; d < 3; ++d) {
                        lo[d] = std::min(lo[d], m_positions[i + d]);
                        hi[d] = std::max(hi[d], m_positions[i + d]);
                    }
                }
                for (const auto& mk : m_markers) {
                    for (int d = 0; d < 3; ++d) {
                        lo[d] = std::min(lo[d], mk.pos[d]);
                        hi[d] = std::max(hi[d], mk.pos[d]);
                    }
                }
                m_center = QVector3D(float(0.5 * (lo[0] + hi[0])),
                                     float(0.5 * (lo[1] + hi[1])),
                                     float(0.5 * (lo[2] + hi[2])));
                const double span = std::max({hi[0] - lo[0], hi[1] - lo[1], hi[2] - lo[2], 1.0});
                m_span = span * 1.35;
                m_pan = QPointF(0.0, 0.0);
                m_fitted = true;
                update();
            }

            std::function<void(int)> onMarkerClicked;

        protected:
            void paintEvent(QPaintEvent*) override
            {
                QPainter p(this);
                p.setRenderHint(QPainter::Antialiasing, true);
                p.fillRect(rect(), MxFunctions::UiPalette::panel());

                if (m_positions.size() < 3) {
                    p.setPen(MxFunctions::UiPalette::muted());
                    p.drawText(rect(), Qt::AlignCenter, QStringLiteral("暂无可显示的模态网格"));
                    return;
                }

                QMatrix4x4 rot;
                rot.rotate(m_pitch, 1.0f, 0.0f, 0.0f);
                rot.rotate(m_yaw, 0.0f, 0.0f, 1.0f);

                const double scale = std::min(width(), height()) / std::max(m_span, 1e-6);
                const QPointF screenCenter(width() * 0.5 + m_pan.x(), height() * 0.5 + m_pan.y());

                const std::size_t nNodes = m_positions.size() / 3;
                std::vector<QVector3D> eyePts(nNodes);
                std::vector<QPointF> scrPts(nNodes);
                for (std::size_t i = 0; i < nNodes; ++i) {
                    const QVector3D w{static_cast<float>(m_positions[3 * i]),
                                      static_cast<float>(m_positions[3 * i + 1]),
                                      static_cast<float>(m_positions[3 * i + 2])};
                    const QVector3D e = rot.map(w - m_center);
                    eyePts[i] = e;
                    scrPts[i] = QPointF(screenCenter.x() + e.x() * scale,
                                        screenCenter.y() - e.y() * scale);
                }

                double maxS = 1e-12;
                for (double s : m_scalars)
                    maxS = std::max(maxS, s);

                if (!m_tris.empty()) {
                    struct TriDraw {
                        float depth;
                        int a, b, c;
                        QColor fill;
                    };
                    std::vector<TriDraw> drawList;
                    drawList.reserve(m_tris.size() / 3);
                    const QVector3D lightDir = QVector3D(0.35f, 0.45f, 0.82f).normalized();
                    for (std::size_t t = 0; t + 2 < m_tris.size(); t += 3) {
                        const int ia = m_tris[t], ib = m_tris[t + 1], ic = m_tris[t + 2];
                        if (ia < 0 || ib < 0 || ic < 0 ||
                            std::size_t(ia) >= nNodes || std::size_t(ib) >= nNodes || std::size_t(ic) >= nNodes)
                            continue;
                        const QVector3D& ea = eyePts[ia];
                        const QVector3D& eb = eyePts[ib];
                        const QVector3D& ec = eyePts[ic];
                        const QVector3D n = QVector3D::normal(eb - ea, ec - ea);
                        const double shade = 0.42 + 0.58 * std::abs(double(QVector3D::dotProduct(n, lightDir)));
                        double sVal = 0.0;
                        if (m_scalars.size() == nNodes)
                            sVal = (m_scalars[ia] + m_scalars[ib] + m_scalars[ic]) / (3.0 * maxS);
                        const QColor base = m_scalars.empty() ? QColor(150, 180, 215) : jetColor(sVal);
                        const QColor shaded(int(std::clamp(base.red() * shade, 0.0, 255.0)),
                                            int(std::clamp(base.green() * shade, 0.0, 255.0)),
                                            int(std::clamp(base.blue() * shade, 0.0, 255.0)));
                        drawList.push_back({(ea.z() + eb.z() + ec.z()) / 3.0f, ia, ib, ic, shaded});
                    }
                    std::sort(drawList.begin(), drawList.end(),
                              [](const TriDraw& l, const TriDraw& r) { return l.depth < r.depth; });
                    p.setPen(QPen(QColor(40, 50, 65, 45), 0.6));
                    for (const auto& td : drawList) {
                        const QPointF poly[3] = {scrPts[td.a], scrPts[td.b], scrPts[td.c]};
                        p.setBrush(td.fill);
                        p.drawPolygon(poly, 3);
                    }
                } else {
                    for (std::size_t i = 0; i < nNodes; ++i) {
                        const double sVal = (i < m_scalars.size()) ? (m_scalars[i] / maxS) : 0.0;
                        p.setPen(Qt::NoPen);
                        p.setBrush(m_scalars.empty() ? QColor(70, 130, 190) : jetColor(sVal));
                        p.drawEllipse(scrPts[i], 2.5, 2.5);
                    }
                }

                m_projectedMarkers.clear();
                for (const auto& mk : m_markers) {
                    const QVector3D w(float(mk.pos[0]), float(mk.pos[1]), float(mk.pos[2]));
                    const QVector3D e = rot.map(w - m_center);
                    const QPointF sp(screenCenter.x() + e.x() * scale, screenCenter.y() - e.y() * scale);
                    m_projectedMarkers.push_back({sp, mk.id});
                    p.setPen(QPen(Qt::white, 1.5));
                    p.setBrush(mk.color);
                    p.drawEllipse(sp, 5.0, 5.0);
                    if (!mk.label.isEmpty()) {
                        p.setPen(mk.color.darker(135));
                        p.drawText(sp + QPointF(7.0, -5.0), mk.label);
                    }
                }

                // 绘制右侧归一化色标图例
                if (!m_scalars.empty()) {
                    const QRect bar(width() - 28, 24, 14, std::max(80, height() - 64));
                    for (int y = 0; y < bar.height(); ++y) {
                        const double ratio = 1.0 - double(y) / std::max(1, bar.height() - 1);
                        p.setPen(jetColor(ratio));
                        p.drawLine(bar.left(), bar.top() + y, bar.right(), bar.top() + y);
                    }
                    p.setPen(QColor(90, 100, 110));
                    p.setBrush(Qt::NoBrush);
                    p.drawRect(bar);
                    p.drawText(bar.left() - 34, bar.top() + 10, QStringLiteral("1.0"));
                    p.drawText(bar.left() - 34, bar.bottom(), QStringLiteral("0.0"));
                }
            }

            void mousePressEvent(QMouseEvent* e) override
            {
                m_lastPos = e->pos();
                m_pressPos = e->pos();
            }

            void mouseMoveEvent(QMouseEvent* e) override
            {
                const QPoint delta = e->pos() - m_lastPos;
                m_lastPos = e->pos();
                if (e->buttons() & Qt::LeftButton) {
                    m_yaw += delta.x() * 0.6f;
                    m_pitch = std::clamp(m_pitch + delta.y() * 0.6f, -175.0f, 5.0f);
                    update();
                } else if (e->buttons() & Qt::RightButton || e->buttons() & Qt::MiddleButton) {
                    m_pan += QPointF(delta.x(), delta.y());
                    update();
                }
            }

            void mouseReleaseEvent(QMouseEvent* e) override
            {
                if (e->button() == Qt::LeftButton && (e->pos() - m_pressPos).manhattanLength() < 5 && onMarkerClicked) {
                    int bestId = -1;
                    double bestD = 12.0;
                    for (const auto& pm : m_projectedMarkers) {
                        if (pm.second < 0) continue;
                        const double d = std::hypot(e->pos().x() - pm.first.x(), e->pos().y() - pm.first.y());
                        if (d < bestD) { bestD = d; bestId = pm.second; }
                    }
                    if (bestId >= 0)
                        onMarkerClicked(bestId);
                }
            }

            void wheelEvent(QWheelEvent* e) override
            {
                const double factor = e->angleDelta().y() > 0 ? 0.88 : 1.14;
                m_span = std::clamp(m_span * factor, 1e-3, 1e9);
                update();
            }

        private:
            std::vector<double> m_positions;
            std::vector<int> m_tris;
            std::vector<double> m_scalars;
            std::vector<MarkerGlyph> m_markers;
            std::vector<std::pair<QPointF, int>> m_projectedMarkers;
            QVector3D m_center{0.0f, 0.0f, 0.0f};
            double m_span = 100.0;
            float m_yaw = -38.0f;
            float m_pitch = -62.0f;
            QPointF m_pan{0.0, 0.0};
            QPoint m_lastPos;
            QPoint m_pressPos;
            bool m_fitted = false;
        };

        QString basisKindLabel(const QString& kind)
        {
            if (kind == QLatin1String("FixedInterface+ResidualVector") || kind == QLatin1String("MNF+ResidualVector"))
                return QStringLiteral("固定接口 + 残余矢量增广模态基（Craig-Bampton + Residual Vector）");
            if (kind == QLatin1String("FixedInterface"))
                return QStringLiteral("固定接口模态基（Craig-Bampton 附着区夹持）");
            if (kind == QLatin1String("FreeBody"))
                return QStringLiteral("自由体模态基");
            if (kind == QLatin1String("MNF"))
                return QStringLiteral("外部 MNF 模态中性文件基");
            return kind;
        }
    } // namespace

    static QDialog* showInspectedModes(QWidget* parent, int autoCount,
                                     const MotionOcc::NativeMotionDocument& document,
                                     const std::vector<MotionOcc::RigidFlexResult>& results,
                                     const QString& importedTitle,
                                     std::function<void()> onBindMnf)
    {
        auto* dialog = new MechMainWindow::mFramelessDialog(motionDialogParent(parent));
        dialog->setAttribute(Qt::WA_DeleteOnClose);
        dialog->setObjectName("mxModeInspectorDialog");
        dialog->setWindowTitle(!importedTitle.isEmpty()
            ? QStringLiteral("MNF 振型检查器 · %1").arg(importedTitle)
            : QStringLiteral("柔性体真实模态与振型检查器"));
        dialog->resize(1080, 720);

        struct State {
            MotionOcc::NativeMotionDocument doc;
            std::vector<MotionOcc::RigidFlexResult> list;
            QString impName;
            QComboBox* bodyCombo = nullptr;
            QLabel* descLbl = nullptr;
            QTableWidget* freqTable = nullptr;
            QTableWidget* patchTable = nullptr;
            MxFunctions::mCalcLineEdit* ampEdit = nullptr;
            MxFunctions::mCalcLineEdit* speedEdit = nullptr;
            QSlider* phaseSlider = nullptr;
            QCheckBox* showAttachChk = nullptr;
            QPushButton* playBtn = nullptr;
            QLabel* statusLbl = nullptr;
            ModeMeshPreviewCanvas* canvas = nullptr;
            QTimer* timer = nullptr;
            QElapsedTimer clock;

            const MotionOcc::RigidFlexResult* current() const {
                const int idx = bodyCombo->currentIndex();
                return (idx >= 0 && std::size_t(idx) < list.size()) ? &list[std::size_t(idx)] : nullptr;
            }
        };

        auto state = std::make_shared<State>();
        state->doc = document;
        state->list = results;
        state->impName = importedTitle;

        auto* rootLayout = new QVBoxLayout();
        auto* splitter = new QSplitter(dialog);
        rootLayout->addWidget(splitter, 1);

        auto* leftPane = new QWidget(splitter);
        auto* leftLayout = new QVBoxLayout(leftPane);
        state->bodyCombo = new QComboBox(leftPane);
        state->bodyCombo->setObjectName("mxModeInspectorBody");
        if (!importedTitle.isEmpty()) {
            state->bodyCombo->addItem(importedTitle);
        } else {
            for (const auto& r : state->list) {
                // 自动柔性体也可由中性文件缩减。来源按求解任务确定，两种对象可以共用相同编号。
                const bool imported=autoCount<0?r.modalBasis.kind=="MNF":state->bodyCombo->count()>=autoCount;
                const QString col = imported ? QStringLiteral("importedMnfBodies") : QStringLiteral("autoFlexBodies");
                const QString nm = state->doc.entity(col, r.flexId).value("name").toString(QStringLiteral("柔性体"));
                state->bodyCombo->addItem(nm);
            }
        }
        leftLayout->addWidget(state->bodyCombo);

        state->descLbl = new QLabel(leftPane);
        state->descLbl->setWordWrap(true);
        leftLayout->addWidget(state->descLbl);

        state->freqTable = new QTableWidget(0, 3, leftPane);
        state->freqTable->setObjectName(QStringLiteral("mxModeInspectorFreqTable"));
        state->freqTable->setHorizontalHeaderLabels({
            !importedTitle.isEmpty() ? QStringLiteral("MNF 模态号") : QStringLiteral("阶次"),
            QStringLiteral("固有频率 (Hz)"),
            QStringLiteral("周期 (s)")
        });
        state->freqTable->setSelectionBehavior(QAbstractItemView::SelectRows);
        state->freqTable->setSelectionMode(QAbstractItemView::SingleSelection);
        state->freqTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
        state->freqTable->verticalHeader()->hide();
        state->freqTable->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
        leftLayout->addWidget(state->freqTable, 2);

        auto* form = new QFormLayout();
        state->ampEdit = new MxFunctions::mCalcLineEdit(QStringLiteral("1"), MxFunctions::mCalcLineEdit::CalcMode::NonNegative, leftPane);
        state->ampEdit->setUnit(QStringLiteral("mm"));
        form->addRow(new PanelLabel(QStringLiteral("峰值幅值:")), state->ampEdit);

        state->speedEdit = new MxFunctions::mCalcLineEdit(QStringLiteral("0.6"), MxFunctions::mCalcLineEdit::CalcMode::NoEmptyAndPositive, leftPane);
        state->speedEdit->setUnit(QStringLiteral("Hz"));
        form->addRow(new PanelLabel(QStringLiteral("动画频率:")), state->speedEdit);

        state->phaseSlider = new QSlider(Qt::Horizontal, leftPane);
        state->phaseSlider->setRange(-1000, 1000);
        state->phaseSlider->setValue(1000);
        form->addRow(new PanelLabel(QStringLiteral("振型相位:")), state->phaseSlider);
        leftLayout->addLayout(form);

        state->playBtn = new QPushButton(QStringLiteral("播放振型动画"), leftPane);
        styleMotionSecondaryButton(state->playBtn);
        leftLayout->addWidget(state->playBtn);

        state->showAttachChk = new QCheckBox(QStringLiteral("显示附着接口节点"), leftPane);
        state->showAttachChk->setChecked(true);
        leftLayout->addWidget(state->showAttachChk);

        state->patchTable = new QTableWidget(0, 3, leftPane);
        state->patchTable->setHorizontalHeaderLabels({QStringLiteral("接口组"), QStringLiteral("节点数"), QStringLiteral("节点列表")});
        state->patchTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
        state->patchTable->verticalHeader()->hide();
        state->patchTable->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
        state->patchTable->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
        state->patchTable->horizontalHeader()->setSectionResizeMode(2, QHeaderView::Stretch);
        leftLayout->addWidget(state->patchTable, 1);

        state->canvas = new ModeMeshPreviewCanvas(splitter);
        splitter->addWidget(leftPane);
        splitter->addWidget(state->canvas);
        splitter->setStretchFactor(1, 2);
        splitter->setSizes({390, 670});

        state->statusLbl = new QLabel(dialog);
        state->statusLbl->setWordWrap(true);
        rootLayout->addWidget(state->statusLbl);

        auto* btnBox = new QDialogButtonBox(QDialogButtonBox::Close, dialog);
        localizeDialogButtonBox(btnBox);
        auto* exportCsvBtn = btnBox->addButton(QStringLiteral("导出频率与振型 CSV…"), QDialogButtonBox::ActionRole);
        auto* fitBtn = btnBox->addButton(QStringLiteral("适屏显示"), QDialogButtonBox::ActionRole);
        exportCsvBtn->setObjectName("mxModeInspectorExport");
        styleMotionSecondaryButton(exportCsvBtn, true);
        styleMotionSecondaryButton(fitBtn, true);
        if (onBindMnf) {
            auto* bindBtn = btnBox->addButton(QStringLiteral("绑定到运动体…"), QDialogButtonBox::ActionRole);
            styleMotionPrimaryButton(bindBtn, true);
            QObject::connect(bindBtn, &QPushButton::clicked, dialog, [onBindMnf]() { onBindMnf(); });
        }
        rootLayout->addWidget(btnBox);
        dialog->setExternalLayout(rootLayout, true);

        state->timer = new QTimer(dialog);
        state->timer->setInterval(30);

        const auto redraw = [state]() {
            const auto* res = state->current();
            if (!res) return;
            MotionOcc::FlexModeSample sample;
            QString err;
            const int modeRow = std::max(0, state->freqTable->currentRow());
            const double ampVal = std::max(0.0, evalMotionCalcOrDefault(state->ampEdit, 1.0));
            if (!MotionOcc::sampleFlexMode(*res, modeRow, ampVal,
                                           state->phaseSlider->value() / 1000.0, sample, err)) {
                state->statusLbl->setText(err);
                return;
            }
            std::vector<ModeMeshPreviewCanvas::MarkerGlyph> markers;
            if (state->showAttachChk->isChecked()) {
                for (std::size_t g = 0; g < res->modalBasis.attachmentGroups.size(); ++g) {
                    const QColor col = QColor::fromHsv(int(g * 77) % 360, 220, 200);
                    for (int idx : res->modalBasis.attachmentGroups[g]) {
                        if (idx >= 0 && std::size_t(3 * idx + 2) < sample.positions.size()) {
                            markers.push_back({{sample.positions[3 * idx], sample.positions[3 * idx + 1], sample.positions[3 * idx + 2]},
                                               col, {}, -1});
                        }
                    }
                }
            }
            state->canvas->setMesh(sample.positions, res->surfaceTriangles, sample.magnitudes, std::move(markers));
            const auto& srcIds = res->modalBasis.sourceModeIds;
            const int dispMode = (modeRow >= 0 && std::size_t(modeRow) < srcIds.size()) ? srcIds[std::size_t(modeRow)] : (modeRow + 1);
            state->statusLbl->setText(QStringLiteral("第 %1 阶 · 固有频率 %2 Hz · 显示峰值 %3 mm")
                                          .arg(dispMode).arg(sample.frequencyHz, 0, 'g', 8).arg(ampVal, 0, 'g', 5));
        };

        const auto reloadBody = [state, redraw]() {
            state->timer->stop();
            state->playBtn->setText(QStringLiteral("播放振型动画"));
            state->freqTable->setRowCount(0);
            state->patchTable->setRowCount(0);
            const auto* res = state->current();
            if (!res) return;

            QString err;
            if (!MotionOcc::validateFlexModes(*res, err)) {
                state->statusLbl->setText(err);
                return;
            }

            double span = 10.0;
            if (res->referenceNodes.size() >= 3) {
                for (int d = 0; d < 3; ++d) {
                    double lo = res->referenceNodes[d], hi = lo;
                    for (std::size_t n = 0; n < res->referenceNodes.size() / 3; ++n) {
                        lo = std::min(lo, res->referenceNodes[3 * n + d]);
                        hi = std::max(hi, res->referenceNodes[3 * n + d]);
                    }
                    span = std::max(span, hi - lo);
                }
            }
            {
                const QSignalBlocker b1(state->ampEdit);
                state->ampEdit->setExpression(QString::number(std::max(1e-4, span * 0.06), 'g', 5));
            }

            const auto& basis = res->modalBasis;
            const int totalModes = static_cast<int>(basis.frequenciesHz.size());
            const int resModes = std::clamp(basis.residualModeCount, 0, totalModes);
            const int normalModes = totalModes - resModes;
            state->descLbl->setText(resModes > 0
                ? QStringLiteral("%1 · 节点 %2 个 · 共 %3 阶（主模态 %4 + 残余矢量 %5）")
                      .arg(basisKindLabel(basis.kind))
                      .arg(res->referenceNodes.size() / 3)
                      .arg(totalModes)
                      .arg(normalModes)
                      .arg(resModes)
                : QStringLiteral("%1 · 节点 %2 个 · 共 %3 阶模态")
                      .arg(basisKindLabel(basis.kind))
                      .arg(res->referenceNodes.size() / 3)
                      .arg(totalModes));

            {
                const QSignalBlocker bf(state->freqTable);
                state->freqTable->setRowCount(totalModes);
                for (int m = 0; m < state->freqTable->rowCount(); ++m) {
                    const double f = basis.frequenciesHz[std::size_t(m)];
                    const int modeId = std::size_t(m) < basis.sourceModeIds.size() ? basis.sourceModeIds[std::size_t(m)] : (m + 1);
                    const bool isRes = (resModes > 0 && m >= normalModes);
                    const QString modeText = (resModes > 0)
                        ? QStringLiteral("%1 [%2]").arg(modeId).arg(isRes ? QStringLiteral("残余矢量") : QStringLiteral("主模态"))
                        : QString::number(modeId);
                    state->freqTable->setItem(m, 0, new QTableWidgetItem(modeText));
                    state->freqTable->setItem(m, 1, new QTableWidgetItem(QString::number(f, 'g', 10)));
                    state->freqTable->setItem(m, 2, new QTableWidgetItem(f > 1e-12 ? QString::number(1.0 / f, 'g', 7) : QStringLiteral("—")));
                }
                if (state->freqTable->rowCount() > 0)
                    state->freqTable->selectRow(0);
            }

            {
                const QSignalBlocker bp(state->patchTable);
                state->patchTable->setRowCount(static_cast<int>(basis.attachmentGroups.size()));
                for (int g = 0; g < state->patchTable->rowCount(); ++g) {
                    QStringList ids;
                    for (int n : basis.attachmentGroups[std::size_t(g)]) {
                        const int dispId = (!state->impName.isEmpty() && std::size_t(n) < res->sourceNodeIds.size())
                            ? res->sourceNodeIds[std::size_t(n)]
                            : n;
                        ids.append(QString::number(dispId));
                    }
                    state->patchTable->setItem(g, 0, new QTableWidgetItem(QString::number(g + 1)));
                    state->patchTable->setItem(g, 1, new QTableWidgetItem(QString::number(ids.size())));
                    state->patchTable->setItem(g, 2, new QTableWidgetItem(ids.join(QStringLiteral(", "))));
                }
            }

            redraw();
            state->canvas->fitView();
        };

        QObject::connect(state->bodyCombo, qOverload<int>(&QComboBox::currentIndexChanged), dialog, [reloadBody](int) { reloadBody(); });
        QObject::connect(state->freqTable, &QTableWidget::currentCellChanged, dialog, [redraw](int, int, int, int) { redraw(); });
        QObject::connect(state->ampEdit, &QLineEdit::editingFinished, dialog, [redraw]() { redraw(); });
        QObject::connect(state->phaseSlider, &QSlider::valueChanged, dialog, [redraw](int) { redraw(); });
        QObject::connect(state->showAttachChk, &QCheckBox::toggled, dialog, [redraw](bool) { redraw(); });
        QObject::connect(fitBtn, &QPushButton::clicked, dialog, [state]() { state->canvas->fitView(); });
        QObject::connect(state->playBtn, &QPushButton::clicked, dialog, [state]() {
            if (state->timer->isActive()) {
                state->timer->stop();
                state->playBtn->setText(QStringLiteral("播放振型动画"));
            } else {
                state->clock.restart();
                state->timer->start();
                state->playBtn->setText(QStringLiteral("暂停振型动画"));
            }
        });
        QObject::connect(state->timer, &QTimer::timeout, dialog, [state]() {
            constexpr double pi = 3.14159265358979323846;
            const double spd = std::clamp(evalMotionCalcOrDefault(state->speedEdit, 0.6), 0.05, 10.0);
            state->phaseSlider->setValue(int(1000.0 * std::cos(2.0 * pi * spd * state->clock.elapsed() / 1000.0)));
        });
        QObject::connect(exportCsvBtn, &QPushButton::clicked, dialog, [state, dialog]() {
            const auto* res = state->current();
            if (!res) return;
            QString path = QFileDialog::getSaveFileName(dialog, QStringLiteral("导出真实模态 CSV"),
                                                        QStringLiteral("flex_modes.csv"), QStringLiteral("CSV (*.csv)"));
            if (path.isEmpty()) return;
            QString err;
            if (MotionOcc::exportFlexModesCsv(path, *res, err))
                state->statusLbl->setText(QStringLiteral("已导出：%1").arg(path));
            else
                state->statusLbl->setText(err);
        });
        QObject::connect(btnBox, &QDialogButtonBox::rejected, dialog, &QDialog::close);

        reloadBody();
        dialog->show();
        return dialog;
    }

    QDialog* openMotionModeInspector(QWidget* parent,
                                     const MotionOcc::NativeMotionDocument& document,
                                     const std::vector<MotionOcc::RigidFlexResult>& results,
                                     const QString& importedTitle,
                                     std::function<void()> onBindMnf)
    {
        return showInspectedModes(parent,-1,document,results,importedTitle,std::move(onBindMnf));
    }

    void inspectAutoFlexModesInteractive(QWidget* parent, int flexId)
    {
        if (!getCVM || !getCVM->getModelData())
            return;
        ModelData::mModelData* model = getCVM->getModelData();
        const int modelId = model->getModelDataID();
        auto& rec = mxMotionRecord(model);
        syncRecordToDocument(model, rec);

        std::vector<int> targetIds;
        if (flexId >= 0) {
            targetIds.push_back(flexId);
        } else {
            for (int id : rec.autoFlexes.getAllIDs())
                targetIds.push_back(id);
        }

        struct PendingFlexJob {
            int id = -1;
            MotionOcc::NativeMotionInput input;
        };
        struct PendingMnfJob {
            int id = -1;
            int bodyId = -1;
            QString mnfPath;
            QJsonObject definition;
            std::vector<int> fallbackTris;
        };

        std::vector<PendingFlexJob> flexJobs;
        for (int id : targetIds) {
            auto* af = rec.autoFlexes.getData(id);
            if (flexId < 0 && af && !af->isEnabled())
                continue;
            PendingFlexJob job;
            job.id = id;
            QString err;
            if (!prepareSingleAutoFlexInput(model, rec, id, job.input, err, [](const QString& m) {
                    emit MxFunctions::mGlobalSignals::getInstance()->outputMessageSig(m, false);
                })) {
                if (flexId >= 0) {
                    emit MxFunctions::mGlobalSignals::getInstance()->outputMessageSig(
                        QStringLiteral("[模态检查] %1").arg(err), true);
                    if (!qApp->property("mxmotion_silent_ui").toBool())
                        MechMainWindow::mFramelessMessageBox::warning(motionDialogParent(parent), QStringLiteral("模态检查失败"), err);
                    return;
                }
                continue;
            }
            flexJobs.push_back(std::move(job));
        }

        std::vector<PendingMnfJob> mnfJobs;
        if (flexId < 0) {
            for (const auto& entry : rec.extDoc.collection("importedMnfBodies")) {
                const auto def = entry.toObject();
                if (!def.value("enabled").toBool(true))
                    continue;
                PendingMnfJob mj;
                mj.definition = def;
                mj.id = def.value("id").toInt(-1);
                mj.bodyId = def.value("targetBodyId").toInt(-1);
                mj.mnfPath = resolveMnfAssetOnDisk(rec, def.value("mnfFile").toString());
                if (def.contains("fallbackSurfaceTriangles")) {
                    for (const auto& tv : def.value("fallbackSurfaceTriangles").toArray())
                        mj.fallbackTris.push_back(tv.toInt());
                }
                mnfJobs.push_back(std::move(mj));
            }
        }

        if (flexJobs.empty() && mnfJobs.empty()) {
            if (!qApp->property("mxmotion_silent_ui").toBool()) {
                MechMainWindow::mFramelessMessageBox::information(motionDialogParent(parent),
                                                                  QStringLiteral("模态检查"),
                                                                  QStringLiteral("当前模型尚未启用可用的自动柔性体或 MNF 柔性体。"));
            }
            return;
        }

        // 按原顺序先计算自动柔性体，只有成功的自动项写入模态检查缓存。
        auto autoCount=std::make_shared<int>(0);
        auto runCompute = [flexJobs, mnfJobs, flexId, autoCount](std::vector<MotionOcc::RigidFlexResult>& outComputed, QString& outFatalErr) -> bool {
            outComputed.clear();
            outFatalErr.clear();
            for (const auto& job : flexJobs) {
                MotionOcc::RigidFlexResult modeRes;
                QString err;
                if (MotionOcc::inspectNativeFlexModes(job.input, job.id, modeRes, err) != MotionOcc::SolveStatus::Completed) {
                    if (flexId >= 0) {
                        outFatalErr = err;
                        return false;
                    }
                    continue;
                }
                modeRes.flexId = job.id;
                outComputed.push_back(std::move(modeRes));
            }
            *autoCount=static_cast<int>(outComputed.size());
            for (const auto& mj : mnfJobs) {
                MotionOcc::RigidFlexResult mnfPreview;
                QString mnfErr;
                if (MotionOcc::readMnfSelection(mj.mnfPath, mj.definition, mnfPreview, mnfErr)) {
                    mnfPreview.flexId = mj.id;
                    mnfPreview.bodyId = mj.bodyId;
                    if (mnfPreview.surfaceTriangles.empty() && !mj.fallbackTris.empty())
                        mnfPreview.surfaceTriangles = mj.fallbackTris;
                    outComputed.push_back(std::move(mnfPreview));
                }
            }
            return true;
        };

        const bool silentUi = qApp && qApp->property("mxmotion_silent_ui").toBool();
        if (silentUi) {
            std::vector<MotionOcc::RigidFlexResult> computed;
            QString fatalErr;
            if (!runCompute(computed, fatalErr)) {
                emit MxFunctions::mGlobalSignals::getInstance()->outputMessageSig(
                    QStringLiteral("[模态检查] %1").arg(fatalErr), true);
                return;
            }
            for (int i=0;i<*autoCount;++i) {
                const auto& r=computed[size_t(i)];
                if (r.flexId >= 0)
                    rec.inspectedModes[r.flexId] = r;
            }
            if (!computed.empty())
                showInspectedModes(parent,*autoCount,rec.extDoc,computed,{},{});
            return;
        }

        // 交互式 GUI 模式：在后台工作线程执行特征值求解 / MxSim 模态缩减与 MNF 解析，避免阻塞主窗口
        QWidget* hostWin = motionDialogParent(parent);
        auto* progressDlg = new MechMainWindow::mFramelessDialog(hostWin);
        progressDlg->setTitleBarCloseOnly(true);
        progressDlg->setWindowTitle(QStringLiteral("模态检查"));
        progressDlg->setWindowModality(Qt::WindowModal);
        auto* pLay = new QVBoxLayout();
        const int inset = MxFunctions::UiMetrics::windowInset() * 2;
        pLay->setContentsMargins(inset, MxFunctions::UiMetrics::rowGap() * 2, inset, MxFunctions::UiMetrics::rowGap() * 2);
        pLay->setSpacing(MxFunctions::UiMetrics::rowGap() + 2);
        pLay->addWidget(new QLabel(QStringLiteral("正在后台计算模态频率与三维振型...")));
        auto* bar = new QProgressBar();
        bar->setRange(0, 0);
        bar->setFixedHeight(MxFunctions::UiMetrics::controlHeight());
        pLay->addWidget(bar);
        progressDlg->setExternalLayout(pLay, true);
        progressDlg->resize(400, 132);
        progressDlg->show();

        class ModeInspectThread final : public QThread
        {
        public:
            std::function<bool(std::vector<MotionOcc::RigidFlexResult>&, QString&)> fn;
            std::vector<MotionOcc::RigidFlexResult> computed;
            QString fatalErr;
            bool ok = false;
            explicit ModeInspectThread(QObject* p = nullptr) : QThread(p) {}
        protected:
            void run() override { ok = fn(computed, fatalErr); }
        };

        QPointer<QWidget> parentGuard(parent);
        QPointer<MechMainWindow::mFramelessDialog> dlgGuard(progressDlg);
        auto* worker = new ModeInspectThread(qApp);
        worker->fn = std::move(runCompute);
        QObject::connect(worker, &QThread::finished, qApp, [worker, dlgGuard, parentGuard, modelId, autoCount]() {
            const bool ok = worker->ok;
            const QString fatalErr = worker->fatalErr;
            auto computed = std::move(worker->computed);
            worker->deleteLater();

            if (dlgGuard) {
                dlgGuard->blockSignals(true);
                dlgGuard->close();
                dlgGuard->deleteLater();
            }

            QWidget* host = motionDialogParent(parentGuard.data());
            if (!ok) {
                emit MxFunctions::mGlobalSignals::getInstance()->outputMessageSig(
                    QStringLiteral("[模态检查] %1").arg(fatalErr), true);
                MechMainWindow::mFramelessMessageBox::warning(host, QStringLiteral("模态求解失败"), fatalErr);
                return;
            }
            if (computed.empty()) {
                MechMainWindow::mFramelessMessageBox::information(host, QStringLiteral("模态检查"),
                                                                  QStringLiteral("当前模型尚未启用可用的自动柔性体或 MNF 柔性体。"));
                return;
            }
            ModelData::mModelData* liveMd = nullptr;
            if (auto* vm = MechPreData::mViewportModelManager::getInstance()->getViewportModel(modelId))
                liveMd = vm->getModelData();
            if (!liveMd && getCVM && getCVM->getModelData() && getCVM->getModelData()->getModelDataID() == modelId)
                liveMd = getCVM->getModelData();
            if (!liveMd)
                return;
            auto& liveRec = mxMotionRecord(liveMd);
            for (int i=0;i<*autoCount;++i) {
                const auto& r=computed[size_t(i)];
                if (r.flexId >= 0)
                    liveRec.inspectedModes[r.flexId] = r;
            }
            showInspectedModes(parentGuard ? parentGuard.data() : host,*autoCount,liveRec.extDoc,computed,{},{});
        });
        worker->start();
    }

    namespace
    {
        QJsonArray buildFallbackMnfSurfaceTriangles(ModelData::mModelData* model,
                                                    int bodyId,
                                                    const MotionOcc::RigidFlexResult& preview,
                                                    const std::array<double, 3>& tr,
                                                    const std::array<double, 3>& eu)
        {
            QJsonArray out;
            if (!model || bodyId < 0 || !preview.surfaceTriangles.empty() || preview.sourceNodeIds.empty())
                return out;

            const std::set<int> partIds = MechMainWindow::mMotionRefMap::getSet(
                MxFunctions::Physical_MotionBody, bodyId, MxFunctions::Physical_Part);

            std::vector<double> coords;
            std::vector<int> tets;
            std::map<int, int> g2l;
            if (!mMotionFlexBridge::collectBodyTetraMesh(model, partIds, 0.0, coords, tets, g2l, [](const QString&) {}, bodyId, -1)
                || tets.size() < 4)
                return out;

            std::map<int, int> l2g;
            for (const auto& kv : g2l)
                l2g[kv.second] = kv.first;

            std::map<int, int> idToMnfRow;
            for (std::size_t r = 0; r < preview.sourceNodeIds.size(); ++r)
                idToMnfRow[preview.sourceNodeIds[r]] = static_cast<int>(r);

            constexpr double d2r = 3.14159265358979323846 / 180.0;
            const auto rot = motion::Q_from_AngZ(eu[2] * d2r) * motion::Q_from_AngY(eu[1] * d2r) * motion::Q_from_AngX(eu[0] * d2r);
            const motion::MotionFrame<> refPose(motion::MotionVector<>(tr[0], tr[1], tr[2]), rot);

            const int nLocal = static_cast<int>(coords.size() / 3);
            std::vector<int> localToMnf(nLocal, -1);
            int directMatched = 0;
            for (int l = 0; l < nLocal; ++l) {
                const auto gIt = l2g.find(l);
                if (gIt != l2g.end()) {
                    const auto mIt = idToMnfRow.find(gIt->second);
                    if (mIt != idToMnfRow.end()) {
                        localToMnf[l] = mIt->second;
                        ++directMatched;
                    }
                }
            }

            if (directMatched < nLocal / 2 && preview.sourceNodeIds.size() <= 30000) {
                std::vector<std::array<double, 3>> mnfWorld(preview.sourceNodeIds.size());
                for (std::size_t r = 0; r < preview.sourceNodeIds.size(); ++r) {
                    const auto* loc = preview.referenceNodes.data() + 3 * r;
                    const auto w = refPose.TransformPointLocalToParent(motion::MotionVector<>(loc[0], loc[1], loc[2]));
                    mnfWorld[r] = {w.x(), w.y(), w.z()};
                }
                for (int l = 0; l < nLocal; ++l) {
                    if (localToMnf[l] >= 0)
                        continue;
                    double bestD2 = 0.05 * 0.05;
                    int bestR = -1;
                    for (std::size_t r = 0; r < mnfWorld.size(); ++r) {
                        const double dx = mnfWorld[r][0] - coords[3 * l];
                        const double dy = mnfWorld[r][1] - coords[3 * l + 1];
                        const double dz = mnfWorld[r][2] - coords[3 * l + 2];
                        const double d2 = dx * dx + dy * dy + dz * dz;
                        if (d2 <= bestD2) {
                            bestD2 = d2;
                            bestR = static_cast<int>(r);
                        }
                    }
                    localToMnf[l] = bestR;
                }
            }

            struct FaceKey {
                int a, b, c;
                bool operator<(const FaceKey& o) const {
                    return std::tie(a, b, c) < std::tie(o.a, o.b, o.c);
                }
            };
            struct FaceVal {
                int count = 0;
                std::array<int, 3> oriented{};
            };
            std::map<FaceKey, FaceVal> faceMap;
            const std::size_t nTets = tets.size() / 4;
            static constexpr int kTetFaces[4][4] = {
                {0, 1, 2, 3}, {0, 3, 1, 2}, {1, 3, 2, 0}, {0, 2, 3, 1}
            };
            auto ptOf = [&](int l) {
                return QVector3D(float(coords[3 * l]), float(coords[3 * l + 1]), float(coords[3 * l + 2]));
            };
            for (std::size_t t = 0; t < nTets; ++t) {
                const int v[4] = {tets[4 * t], tets[4 * t + 1], tets[4 * t + 2], tets[4 * t + 3]};
                for (const auto& f : kTetFaces) {
                    int i0 = v[f[0]], i1 = v[f[1]], i2 = v[f[2]], opp = v[f[3]];
                    if (i0 < 0 || i1 < 0 || i2 < 0 || opp < 0 || i0 >= nLocal || i1 >= nLocal || i2 >= nLocal || opp >= nLocal)
                        continue;
                    int s[3] = {i0, i1, i2};
                    std::sort(s, s + 3);
                    auto& fv = faceMap[{s[0], s[1], s[2]}];
                    ++fv.count;
                    if (fv.count == 1) {
                        const QVector3D p0 = ptOf(i0), p1 = ptOf(i1), p2 = ptOf(i2), po = ptOf(opp);
                        const QVector3D nrm = QVector3D::crossProduct(p1 - p0, p2 - p0);
                        if (QVector3D::dotProduct(nrm, p0 - po) < 0.0f)
                            std::swap(i1, i2);
                        fv.oriented = {i0, i1, i2};
                    }
                }
            }

            for (const auto& kv : faceMap) {
                if (kv.second.count != 1)
                    continue;
                const int m0 = localToMnf[kv.second.oriented[0]];
                const int m1 = localToMnf[kv.second.oriented[1]];
                const int m2 = localToMnf[kv.second.oriented[2]];
                if (m0 >= 0 && m1 >= 0 && m2 >= 0 && m0 != m1 && m1 != m2 && m0 != m2) {
                    out.append(m0);
                    out.append(m1);
                    out.append(m2);
                }
            }
            return out;
        }

        bool computeMnfCentroidLocalMm(const QString& mnfPath, std::array<double, 3>& outCenterMm)
        {
            try {
                motion::utils::MnfParseOptions opts;
                opts.include_quadratic_invariants = false;
                const auto data = motion::utils::MotionParserMnf().Parse(mnfPath.toUtf8().toStdString(), opts);
                const double mass = data.matrices.at("INVAR1").data(0, 0) * data.units.si_mass;
                if (!(mass > 0.0) || !std::isfinite(mass))
                    return false;
                const Eigen::Vector3d c = (data.matrices.at("INVAR2").data.transpose()
                    * (data.units.si_mass * data.units.si_length * 1000.0)) / mass;
                outCenterMm = {c.x(), c.y(), c.z()};
                return true;
            } catch (...) {
                return false;
            }
        }

        bool computeModelBodyCentroidMm(ModelData::mModelData* model, const MotionOcc::NativeMotionDocument& doc,
                                        int bodyId, std::array<double, 3>& outCenterMm)
        {
            if (!model || bodyId < 0)
                return false;
            const auto bObj = doc.entity("bodies", bodyId);
            if (bObj.value("isCustomMassProps").toBool(false)) {
                const auto c = bObj.value("centerOfMass").toObject();
                outCenterMm = {c.value("x").toDouble(), c.value("y").toDouble(), c.value("z").toDouble()};
                return true;
            }
            const std::set<int> partIds = MechMainWindow::mMotionRefMap::getSet(
                MxFunctions::Physical_MotionBody, bodyId, MxFunctions::Physical_Part);
            if (!partIds.empty() && model->getGeoEngineDataMgr()) {
                auto& geoEng = model->getGeoEngineDataMgr()->engine();
                const std::vector<int> vecParts(partIds.begin(), partIds.end());
                const auto gm = geoEng.calcCalculatePartMass(vecParts, 7.85e-6);
                if (gm.mass > 1e-12) {
                    outCenterMm = {gm.centroid.x(), gm.centroid.y(), gm.centroid.z()};
                    return true;
                }
            }
            return false;
        }

        QString embedMnfAsset(MotionModelRecord& record, int id, const QString& absPath, const QByteArray* preloadedBytes = nullptr)
        {
            QByteArray payload;
            bool hasPayload = false;
            if (preloadedBytes && !preloadedBytes->isEmpty()) {
                payload = *preloadedBytes;
                hasPayload = true;
            } else {
                QFile mnfFile(absPath);
                if (mnfFile.open(QIODevice::ReadOnly)) {
                    payload = mnfFile.readAll();
                    mnfFile.close();
                    hasPayload = !payload.isEmpty();
                }
            }
            QString storedFileRef = absPath;
            if (hasPayload) {
                const QString assetName = QStringLiteral("mnf_asset_%1.mnf").arg(id);
                record.embeddedAssets.insert(assetName, payload);
                if (!record.extDoc.projectAssetDirectory)
                    record.extDoc.projectAssetDirectory = std::make_shared<QTemporaryDir>();
                if (record.extDoc.projectAssetDirectory->isValid()) {
                    QFile outAsset(QDir(record.extDoc.projectAssetDirectory->path()).filePath(assetName));
                    if (outAsset.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
                        outAsset.write(payload);
                        outAsset.close();
                        record.extDoc.projectAssetNames.insert(assetName);
                        storedFileRef = assetName;
                    }
                }
            }
            return storedFileRef;
        }

    } // namespace

    QString resolveMnfAssetOnDisk(MotionModelRecord& rec, const QString& rawRef)
    {
        const QString trimmed = rawRef.trimmed();
        if (trimmed.isEmpty())
            return {};
        if (rec.extDoc.projectAssetNames.contains(trimmed))
            return rec.extDoc.assetPath(trimmed);
        if (QFileInfo::exists(trimmed))
            return QFileInfo(trimmed).absoluteFilePath();

        const QString fromDoc = rec.extDoc.assetPath(trimmed);
        if (QFileInfo::exists(fromDoc))
            return QFileInfo(fromDoc).absoluteFilePath();

        if (rec.embeddedAssets.contains(trimmed)) {
            if (!rec.extDoc.projectAssetDirectory || !rec.extDoc.projectAssetDirectory->isValid())
                rec.extDoc.projectAssetDirectory = std::make_shared<QTemporaryDir>();
            if (rec.extDoc.projectAssetDirectory->isValid()) {
                // 正式工程中的扁平附件名同时用于预览、求解和 JSON 导出。
                const bool projectName = QFileInfo(trimmed).fileName() == trimmed
                    && !trimmed.contains(':') && trimmed.endsWith(".mnf", Qt::CaseInsensitive);
                const QString safeName = projectName ? trimmed
                    : QStringLiteral("mnf_recovered_%1.mnf").arg(qHash(trimmed) & 0x7fffffffU);
                const QString target = QDir(rec.extDoc.projectAssetDirectory->path()).filePath(safeName);
                const auto& data = rec.embeddedAssets.constFind(trimmed).value();
                QSaveFile out(target);
                if (out.open(QIODevice::WriteOnly) && out.write(data) == data.size() && out.commit()) {
                    if (projectName)
                        rec.extDoc.projectAssetNames.insert(trimmed);
                    return QFileInfo(target).absoluteFilePath();
                }
            }
        }
        return fromDoc;
    }

    void enforceBodyFlexMutualExclusion(ModelData::mModelData* model,
                                        MotionModelRecord& rec,
                                        int targetBodyId,
                                        bool useImportedMnf,
                                        int activeEntityId)
    {
        if (!model || targetBodyId < 0)
            return;
        syncRecordToDocument(model, rec);

        if (useImportedMnf) {
            for (int fid : rec.autoFlexes.getAllIDs()) {
                auto* af = rec.autoFlexes.getData(fid);
                if (!af || !af->isEnabled())
                    continue;
                const int bId = MechMainWindow::mMotionRefMap::get(
                    MxFunctions::Physical_MotionAutoFlex, fid, MxFunctions::Physical_MotionBody);
                if (bId == targetBodyId) {
                    af->setEnabled(false);
                    emit MotionWorkbenchSignals::instance()->createUpdateMotionAutoFlexSig(false, fid);
                }
            }
            const auto mnfArr = rec.extDoc.collection(QStringLiteral("importedMnfBodies"));
            for (const auto& v : mnfArr) {
                QJsonObject row = v.toObject();
                const int mid = row.value("id").toInt(-1);
                if (mid == activeEntityId || row.value("targetBodyId").toInt(-1) != targetBodyId)
                    continue;
                if (row.value("enabled").toBool(true)) {
                    row["enabled"] = false;
                    upsertExtendedEntity(model, rec, QStringLiteral("importedMnfBodies"), row);
                    emit MotionWorkbenchSignals::instance()->createUpdateExtendedEntitySig(
                        QStringLiteral("importedMnfBodies"), mid, false);
                }
            }
        } else {
            const auto mnfArr = rec.extDoc.collection(QStringLiteral("importedMnfBodies"));
            for (const auto& v : mnfArr) {
                QJsonObject row = v.toObject();
                const int mid = row.value("id").toInt(-1);
                if (row.value("targetBodyId").toInt(-1) != targetBodyId)
                    continue;
                if (row.value("enabled").toBool(true)) {
                    row["enabled"] = false;
                    upsertExtendedEntity(model, rec, QStringLiteral("importedMnfBodies"), row);
                    emit MotionWorkbenchSignals::instance()->createUpdateExtendedEntitySig(
                        QStringLiteral("importedMnfBodies"), mid, false);
                }
            }
            for (int fid : rec.autoFlexes.getAllIDs()) {
                if (fid == activeEntityId)
                    continue;
                auto* af = rec.autoFlexes.getData(fid);
                if (!af || !af->isEnabled())
                    continue;
                const int bId = MechMainWindow::mMotionRefMap::get(
                    MxFunctions::Physical_MotionAutoFlex, fid, MxFunctions::Physical_MotionBody);
                if (bId == targetBodyId) {
                    af->setEnabled(false);
                    emit MotionWorkbenchSignals::instance()->createUpdateMotionAutoFlexSig(false, fid);
                }
            }
        }
        syncRecordToDocument(model, rec);
        emit MotionWorkbenchSignals::instance()->extendedDocumentChangedSig(model->getModelDataID());
    }

    int activateExportedMnfForBody(ModelData::mModelData* model,
                                   int targetBodyId,
                                   const QString& mnfPath,
                                   double modalDampingRatio,
                                   const QString& preferredName,
                                   QString* outError)
    {
        return activateExportedMnfWithDamping(model, targetBodyId, mnfPath,
            QJsonObject{{"modalDampingRatio", modalDampingRatio}}, preferredName, outError);
    }

    int activateExportedMnfWithDamping(ModelData::mModelData* model, int targetBodyId,
                                      const QString& mnfPath, const QJsonObject& damping,
                                      const QString& preferredName, QString* outError, const QJsonObject& exportedBindings,
                                      const MotionOcc::RigidFlexResult* preParsedPreview,
                                      const QByteArray* preloadedMnfBytes)
    {
        if (!model || targetBodyId < 0) {
            if (outError) *outError = QStringLiteral("目标模型或运动体无效");
            return -1;
        }
        const QString absPath = QFileInfo(mnfPath).absoluteFilePath();
        MotionOcc::RigidFlexResult localPreview;
        const MotionOcc::RigidFlexResult* previewPtr = preParsedPreview;
        if (!previewPtr) {
            QString err;
            if (!MotionOcc::readMnfModePreview(absPath, localPreview, err)) {
                if (outError) *outError = err;
                return -1;
            }
            previewPtr = &localPreview;
        }
        const MotionOcc::RigidFlexResult& preview = *previewPtr;

        auto& record = mxMotionRecord(model);
        syncRecordToDocument(model, record);

        int existingId = -1;
        QJsonObject previous;
        for (const auto& v : record.extDoc.collection(QStringLiteral("importedMnfBodies"))) {
            const auto o = v.toObject();
            if (o.value("targetBodyId").toInt(-1) == targetBodyId) {
                existingId = o.value("id").toInt(-1);
                previous = o;
                break;
            }
        }
        const bool isNew = (existingId < 0);
        const int id = isNew ? nextExtendedEntityId(record.extDoc, QStringLiteral("importedMnfBodies")) : existingId;

        const std::array<double, 3> tr{0.0, 0.0, 0.0};
        const std::array<double, 3> eu{0.0, 0.0, 0.0};
        QJsonObject bindings;
        for (const auto& jv : record.extDoc.collection(QStringLiteral("joints"))) {
            const auto j = jv.toObject();
            if (j.value("actionBodyId").toInt(-1) != targetBodyId && j.value("baseBodyId").toInt(-1) != targetBodyId)
                continue;
            const int jid = j.value("id").toInt(-1);
            const auto exported = exportedBindings.value(QString::number(jid));
            if (!exported.isUndefined()) {
                if (std::find(preview.sourceNodeIds.begin(), preview.sourceNodeIds.end(), exported.toInt(-1)) == preview.sourceNodeIds.end()) {
                    if (outError) *outError = QStringLiteral("生成的 MNF 中缺少运动副 %1 的实际主节点。").arg(jid);
                    return -1;
                }
                bindings.insert(QString::number(jid), exported);
                continue;
            }
            const auto orig = j.value("origin").toObject();
            const std::array<double, 3> pivot{orig.value("x").toDouble(), orig.value("y").toDouble(), orig.value("z").toDouble()};
            try {
                const auto match = MotionOcc::matchMnfInterfaceNodes(preview, tr, eu, pivot);
                if (!match.candidates.empty())
                    bindings.insert(QString::number(jid), match.candidates.front().nodeId);
            } catch (const std::exception& ex) {
                if (outError) *outError = QString::fromUtf8(ex.what());
                return -1;
            } catch (...) {
                if (outError) *outError = QStringLiteral("MNF 接口节点匹配异常。");
                return -1;
            }
        }

        const QString storedFileRef = embedMnfAsset(record, id, absPath, preloadedMnfBytes);
        QString baseName = previous.value("name").toString().trimmed();
        if (baseName.isEmpty())
            baseName = preferredName.trimmed().isEmpty() ? QFileInfo(absPath).completeBaseName() : preferredName.trimmed();
        if (baseName.isEmpty())
            baseName = QStringLiteral("MNF柔性体");
        QString finalName = baseName;
        if (isNew) {
            QSet<QString> used;
            for (const auto& item : record.extDoc.collection(QStringLiteral("importedMnfBodies")))
                used.insert(item.toObject().value("name").toString().trimmed());
            int idx = 2;
            while (used.contains(finalName))
                finalName = QStringLiteral("%1_%2").arg(baseName).arg(idx++);
        }

        QJsonObject row = previous;
        MotionOcc::clearMnfAttachmentInfo(row);
        row["id"] = id;
        row["name"] = finalName;
        row["enabled"] = true;
        row["targetBodyId"] = targetBodyId;
        row["mnfFile"] = storedFileRef;
        row["jointBindings"] = bindings;
        row["referenceTranslationMm"] = QJsonArray{0.0, 0.0, 0.0};
        row["referenceEuler321Deg"] = QJsonArray{0.0, 0.0, 0.0};
        row["quadraticInvariants"] = previous.value("quadraticInvariants").toBool(false);
        row["useCustomModalDamping"] = true;
        row.remove("rayleighMass");
        row.remove("rayleighStiffness");
        for (auto it = damping.begin(); it != damping.end(); ++it)
            row[it.key()] = it.value();

        const QJsonArray fallbackTris = buildFallbackMnfSurfaceTriangles(model, targetBodyId, preview, tr, eu);
        if (!fallbackTris.isEmpty())
            row["fallbackSurfaceTriangles"] = fallbackTris;

        // 直接用已解析好的表面网格填充预览内存缓存，随后打开 MNF 面板切换树节点时零磁盘 I/O 秒开
        {
            std::vector<int> cachedTris = preview.surfaceTriangles;
            if (cachedTris.empty() && !fallbackTris.isEmpty()) {
                cachedTris.reserve(fallbackTris.size());
                for (const auto& tv : fallbackTris)
                    cachedTris.push_back(tv.toInt(-1));
                MotionOcc::orientSurfaceTrianglesOutward(preview.referenceNodes, cachedTris);
            }
            const QString resolvedAsset = resolveMnfAssetOnDisk(record, storedFileRef);
            mMotionFlexBridge::cacheMnfSurfacePreview(
                model->getModelDataID(), id, resolvedAsset, preview.referenceNodes, cachedTris);
        }

        upsertExtendedEntity(model, record, QStringLiteral("importedMnfBodies"), row);
        enforceBodyFlexMutualExclusion(model, record, targetBodyId, /*useImportedMnf=*/true, id);
        emit MotionWorkbenchSignals::instance()->createUpdateExtendedEntitySig(
            QStringLiteral("importedMnfBodies"), id, isNew);
        if (outError) outError->clear();
        return id;
    }

    void importAndBindMnfInteractive(QWidget* parent, const QString& requestedPath, int existingBindingId)
    {
        QWidget* host = motionDialogParent(parent);
        if (!getCVM || !getCVM->getModelData())
            return;
        ModelData::mModelData* model = getCVM->getModelData();
        auto& rec = mxMotionRecord(model);
        syncRecordToDocument(model, rec);

        QString chosen = requestedPath.trimmed();
        if (!chosen.isEmpty() && !QFileInfo::exists(chosen))
            chosen = resolveMnfAssetOnDisk(rec, chosen);
        if (chosen.isEmpty() && existingBindingId >= 0) {
            const auto prev = rec.extDoc.entity("importedMnfBodies", existingBindingId);
            if (!prev.isEmpty())
                chosen = resolveMnfAssetOnDisk(rec, prev.value("mnfFile").toString());
        }
        if (chosen.isEmpty()) {
            chosen = QFileDialog::getOpenFileName(host, QStringLiteral("导入模态中性文件 (MNF)"),
                                                  QString(), QStringLiteral("模态中性文件 (*.mnf)"));
        }
        if (chosen.isEmpty())
            return;

        const QString absPath = QFileInfo(chosen).absoluteFilePath();
        MotionOcc::RigidFlexResult preview;
        QString err;
        const auto old = existingBindingId >= 0 ? rec.extDoc.entity("importedMnfBodies", existingBindingId) : QJsonObject{};
        const auto reference = old.value("mnfFile").toString();
        const bool sameFile = !reference.isEmpty() && QFileInfo(resolveMnfAssetOnDisk(rec, reference)) == QFileInfo(absPath);
        const bool keepEmbedded = sameFile && old.contains("sourceModalDigest");
        if (!MotionOcc::readMnfSelection(absPath, sameFile ? old : QJsonObject{}, preview, err)) {
            MechMainWindow::mFramelessMessageBox::warning(host, QStringLiteral("读取 MNF 失败"), err);
            return;
        }
        if (sameFile && preview.surfaceTriangles.empty()) {
            const auto prev = rec.extDoc.entity("importedMnfBodies", existingBindingId);
            for (const auto& tv : prev.value("fallbackSurfaceTriangles").toArray())
                preview.surfaceTriangles.push_back(tv.toInt());
            MotionOcc::orientSurfaceTrianglesOutward(preview.referenceNodes, preview.surfaceTriangles);
        }

        const QString fileTitle = keepEmbedded ? old.value("sourceModalFile").toString(old["name"].toString()) : QFileInfo(absPath).fileName();
        auto openBindDialog = [host, model, absPath, preview, fileTitle, existingBindingId, keepEmbedded, reference]() {
            auto& record = mxMotionRecord(model);
            syncRecordToDocument(model, record);
            const auto previous = existingBindingId >= 0 ? record.extDoc.entity("importedMnfBodies", existingBindingId) : QJsonObject{};

            MechMainWindow::mFramelessDialog dlg(host);
            dlg.setWindowTitle(QStringLiteral("绑定 MNF 柔性体 · %1").arg(fileTitle));
            dlg.resize(760, 520);
            auto* root = new QVBoxLayout();
            auto* form = new QFormLayout();

            static constexpr int kAutoCreateBodyTag = -2;
            auto* bodyCombo = new QComboBox(&dlg);
            bodyCombo->setToolTip(QStringLiteral("选择关联的活动运动体；无几何部件模型可直接选择自动新建同名运动体由 MNF 自带质量惯量参与求解"));
            for (const auto& v : record.extDoc.collection("bodies")) {
                const auto b = v.toObject();
                if (!b.value("isFixed").toBool())
                    bodyCombo->addItem(b.value("name").toString(), b.value("id").toInt());
            }
            bodyCombo->addItem(QStringLiteral("自动新建同名运动体"), kAutoCreateBodyTag);
            const int prevBody = previous.value("targetBodyId").toInt(-1);
            if (int idx = bodyCombo->findData(prevBody); idx >= 0)
                bodyCombo->setCurrentIndex(idx);
            else
                bodyCombo->setCurrentIndex(0);
            form->addRow(new PanelLabel(QStringLiteral("目标运动体:")), bodyCombo);

            auto makeVec3Spins = [&](const QJsonArray& initArr, double limit, QPushButton* extraBtn = nullptr) {
                auto* w = new QWidget(&dlg);
                auto* h = new QHBoxLayout(w);
                h->setContentsMargins(0, 0, 0, 0);
                h->setSpacing(4);
                std::array<QDoubleSpinBox*, 3> s{};
                for (int i = 0; i < 3; ++i) {
                    s[i] = new QDoubleSpinBox(w);
                    s[i]->setButtonSymbols(QAbstractSpinBox::NoButtons);
                    s[i]->setDecimals(4);
                    s[i]->setRange(-limit, limit);
                    s[i]->setValue(i < initArr.size() ? initArr[i].toDouble() : 0.0);
                    h->addWidget(s[i], 1);
                }
                if (extraBtn)
                    h->addWidget(extraBtn);
                return std::make_pair(w, s);
            };
            auto* alignBtn = new QPushButton(QStringLiteral("对齐质心"), &dlg);
            alignBtn->setToolTip(QStringLiteral("将外部局部坐标导出的 MNF 质心一键平移对齐到所选 CAD 运动体质心"));
            styleMotionSecondaryButton(alignBtn);
            auto transRow = makeVec3Spins(previous.value("referenceTranslationMm").toArray(), 1e8, alignBtn);
            auto eulerRow = makeVec3Spins(previous.value("referenceEuler321Deg").toArray(), 360.0);
            form->addRow(new PanelLabel(QStringLiteral("原点偏移(mm):")), transRow.first);
            form->addRow(new PanelLabel(QStringLiteral("欧拉角(°):")), eulerRow.first);

            auto* quadChk = new QCheckBox(QStringLiteral("启用二阶速度惯性耦合"), &dlg);
            quadChk->setChecked(previous.value("quadraticInvariants").toBool(false));
            form->addRow(new PanelLabel(QStringLiteral("惯性耦合:")), quadChk);

            auto* dampSpin = new QDoubleSpinBox(&dlg);
            dampSpin->setButtonSymbols(QAbstractSpinBox::NoButtons);
            dampSpin->setDecimals(4);
            dampSpin->setRange(0.0, 2.0);
            dampSpin->setValue(previous.value("modalDampingRatio").toDouble(0.02));
            const bool rayleigh = previous.contains("rayleighMass") || previous.contains("rayleighStiffness");
            if (rayleigh) {
                dampSpin->hide();
                form->addRow(new PanelLabel(QStringLiteral("瑞利阻尼:")), new QLabel(
                    QStringLiteral("α = %1 s⁻¹，β = %2 s").arg(previous.value("rayleighMass").toDouble()).arg(previous.value("rayleighStiffness").toDouble()), &dlg));
            } else {
                form->addRow(new PanelLabel(QStringLiteral("模态阻尼比:")), dampSpin);
            }
            root->addLayout(form);

            auto* table = new QTableWidget(0, 3, &dlg);
            table->setToolTip(QStringLiteral("自动就近匹配该运动体关联的全部运动副节点；后续新增运动副/力元/标记点在求解时也会自动就近匹配"));
            table->setHorizontalHeaderLabels({QStringLiteral("关联运动副"), QStringLiteral("MNF 附着节点"), QStringLiteral("最近距离 (mm)")});
            table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
            table->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
            table->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
            table->verticalHeader()->hide();
            root->addWidget(table, 1);

            const auto storedMap = previous.value("jointBindings").toObject();
            const auto refreshTable = [&]() {
                table->setRowCount(0);
                const int selBody = bodyCombo->currentData().isValid() ? bodyCombo->currentData().toInt() : -1;
                alignBtn->setEnabled(selBody >= 0);
                if (selBody < 0)
                    return;
                const std::array<double, 3> tr{transRow.second[0]->value(), transRow.second[1]->value(), transRow.second[2]->value()};
                const std::array<double, 3> eu{eulerRow.second[0]->value(), eulerRow.second[1]->value(), eulerRow.second[2]->value()};
                for (const auto& jv : record.extDoc.collection("joints")) {
                    const auto j = jv.toObject();
                    if (j.value("actionBodyId").toInt(-1) != selBody && j.value("baseBodyId").toInt(-1) != selBody)
                        continue;
                    const int jid = j.value("id").toInt();
                    const auto orig = j.value("origin").toObject();
                    const std::array<double, 3> pivot{orig.value("x").toDouble(), orig.value("y").toDouble(), orig.value("z").toDouble()};
                    MotionOcc::MnfInterfaceMatch match;
                    try {
                        match = MotionOcc::matchMnfInterfaceNodes(preview, tr, eu, pivot);
                    } catch (...) {
                        continue;
                    }

                    const int row = table->rowCount();
                    table->insertRow(row);
                    const QString jLabel = QStringLiteral("%1 (%2)").arg(j.value("name").toString(), j.value("jointType").toString());
                    auto* jItem = new QTableWidgetItem(jLabel);
                    jItem->setData(Qt::UserRole, jid);
                    table->setItem(row, 0, jItem);

                    auto* nodeCombo = new QComboBox(table);
                    const int savedNode = storedMap.value(QString::number(jid)).toInt(-1);
                    const std::size_t maxItems = std::min<std::size_t>(match.candidates.size(), 64);
                    bool savedIncluded = false;
                    for (std::size_t ci = 0; ci < maxItems; ++ci) {
                        const auto& cand = match.candidates[ci];
                        if (cand.nodeId == savedNode) savedIncluded = true;
                        nodeCombo->addItem(QStringLiteral("节点 %1 (距离 %2 mm)").arg(cand.nodeId).arg(cand.distanceMm, 0, 'g', 4),
                                           cand.nodeId);
                    }
                    if (savedNode >= 0 && !savedIncluded) {
                        for (const auto& cand : match.candidates) {
                            if (cand.nodeId == savedNode) {
                                nodeCombo->addItem(QStringLiteral("节点 %1 (距离 %2 mm)").arg(cand.nodeId).arg(cand.distanceMm, 0, 'g', 4),
                                                   cand.nodeId);
                                break;
                            }
                        }
                    }
                    if (int found = nodeCombo->findData(savedNode); found >= 0)
                        nodeCombo->setCurrentIndex(found);
                    table->setCellWidget(row, 1, nodeCombo);

                    const double dist = match.candidates.empty() ? 0.0 : match.candidates.front().distanceMm;
                    table->setItem(row, 2, new QTableWidgetItem(QString::number(dist, 'g', 5)));
                }
            };

            QObject::connect(alignBtn, &QPushButton::clicked, &dlg, [&]() {
                const int selBody = bodyCombo->currentData().isValid() ? bodyCombo->currentData().toInt() : -1;
                std::array<double, 3> mnfC{}, bodyC{};
                if (!computeMnfCentroidLocalMm(absPath, mnfC) || !computeModelBodyCentroidMm(model, record.extDoc, selBody, bodyC)) {
                    MechMainWindow::mFramelessMessageBox::information(&dlg, QStringLiteral("对齐质心"),
                        QStringLiteral("目标运动体尚无几何质心，请手动指定偏移或直接按 MNF 原始坐标使用。"));
                    return;
                }
                constexpr double d2r = 3.14159265358979323846 / 180.0;
                const auto rot = motion::Q_from_AngZ(eulerRow.second[2]->value() * d2r)
                               * motion::Q_from_AngY(eulerRow.second[1]->value() * d2r)
                               * motion::Q_from_AngX(eulerRow.second[0]->value() * d2r);
                const auto rotMnf = rot.Rotate(motion::MotionVector<>(mnfC[0], mnfC[1], mnfC[2]));
                transRow.second[0]->setValue(bodyC[0] - rotMnf.x());
                transRow.second[1]->setValue(bodyC[1] - rotMnf.y());
                transRow.second[2]->setValue(bodyC[2] - rotMnf.z());
                refreshTable();
            });

            QObject::connect(bodyCombo, qOverload<int>(&QComboBox::currentIndexChanged), &dlg, [refreshTable](int) { refreshTable(); });
            for (int i = 0; i < 3; ++i) {
                QObject::connect(transRow.second[i], qOverload<double>(&QDoubleSpinBox::valueChanged), &dlg, [refreshTable](double) { refreshTable(); });
                QObject::connect(eulerRow.second[i], qOverload<double>(&QDoubleSpinBox::valueChanged), &dlg, [refreshTable](double) { refreshTable(); });
            }
            refreshTable();

            auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dlg);
            localizeDialogButtonBox(buttons);
            root->addWidget(buttons);
            dlg.setExternalLayout(root, true);
            QObject::connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
            QObject::connect(buttons, &QDialogButtonBox::accepted, &dlg, [&]() {
                QJsonObject bindings;
                for (int r = 0; r < table->rowCount(); ++r) {
                    auto* cb = qobject_cast<QComboBox*>(table->cellWidget(r, 1));
                    if (cb && cb->currentData().isValid())
                        bindings.insert(QString::number(table->item(r, 0)->data(Qt::UserRole).toInt()), cb->currentData().toInt());
                }

                QString baseName = previous.value("name").toString(QFileInfo(fileTitle).completeBaseName()).trimmed();
                if (baseName.isEmpty())
                    baseName = QStringLiteral("MNF柔性体");

                int targetBodyId = bodyCombo->currentData().isValid() ? bodyCombo->currentData().toInt() : -1;
                if (targetBodyId == kAutoCreateBodyTag) {
                    auto& bodyMgr = mxMotionModel(model)->getManager<MechMotionData::mMotionBodyManager>(MxFunctions::Physical_MotionBody);
                    const int newBodyId = bodyMgr.createID();
                    QString bodyName = baseName + QStringLiteral("_运动体");
                    int bSuffix = 2;
                    while (mxMotionModel(model)->isExistName(MxFunctions::Physical_MotionBody, bodyName))
                        bodyName = QStringLiteral("%1_运动体_%2").arg(baseName).arg(bSuffix++);
                    auto* newBody = new MechMotionData::mMotionBody(newBodyId, bodyName);
                    newBody->setIsFixed(false);
                    bodyMgr.addData(newBody);
                    targetBodyId = newBodyId;
                    syncRecordToDocument(model, record);
                    emit MotionWorkbenchSignals::instance()->createUpdateMotionBodySig(true, newBodyId);
                }

                const int id = existingBindingId >= 0 ? existingBindingId : nextExtendedEntityId(record.extDoc, QStringLiteral("importedMnfBodies"));
                const QString storedFileRef = keepEmbedded ? reference : embedMnfAsset(record, id, absPath);

                QString finalName = baseName;
                if (existingBindingId < 0) {
                    QSet<QString> used;
                    for (const auto& item : record.extDoc.collection(QStringLiteral("importedMnfBodies")))
                        used.insert(item.toObject().value("name").toString().trimmed());
                    int idx = 2;
                    while (used.contains(finalName))
                        finalName = QStringLiteral("%1_%2").arg(baseName).arg(idx++);
                }

                const std::array<double, 3> tr{transRow.second[0]->value(), transRow.second[1]->value(), transRow.second[2]->value()};
                const std::array<double, 3> eu{eulerRow.second[0]->value(), eulerRow.second[1]->value(), eulerRow.second[2]->value()};

                QJsonObject row = previous;
                if (!keepEmbedded) MotionOcc::clearMnfAttachmentInfo(row);
                row["id"] = id;
                row["name"] = finalName;
                row["enabled"] = true;
                row["targetBodyId"] = targetBodyId;
                row["mnfFile"] = storedFileRef;
                row["jointBindings"] = bindings;
                row["referenceTranslationMm"] = QJsonArray{tr[0], tr[1], tr[2]};
                row["referenceEuler321Deg"] = QJsonArray{eu[0], eu[1], eu[2]};
                row["quadraticInvariants"] = quadChk->isChecked();
                row["useCustomModalDamping"] = true;
                row["modalDampingRatio"] = dampSpin->value();

                const QJsonArray fallbackTris = buildFallbackMnfSurfaceTriangles(model, targetBodyId, preview, tr, eu);
                if (!fallbackTris.isEmpty())
                    row["fallbackSurfaceTriangles"] = fallbackTris;

                {
                    std::vector<int> cachedTris = preview.surfaceTriangles;
                    if (cachedTris.empty() && !fallbackTris.isEmpty()) {
                        cachedTris.reserve(fallbackTris.size());
                        for (const auto& tv : fallbackTris)
                            cachedTris.push_back(tv.toInt(-1));
                        MotionOcc::orientSurfaceTrianglesOutward(preview.referenceNodes, cachedTris);
                    }
                    const QString resolvedAsset = resolveMnfAssetOnDisk(record, storedFileRef);
                    mMotionFlexBridge::cacheMnfSurfacePreview(
                        model->getModelDataID(), id, resolvedAsset, preview.referenceNodes, cachedTris);
                }

                upsertExtendedEntity(model, record, QStringLiteral("importedMnfBodies"), row);
                enforceBodyFlexMutualExclusion(model, record, targetBodyId, /*useImportedMnf=*/true, id);
                emit MotionWorkbenchSignals::instance()->createUpdateExtendedEntitySig(
                    QStringLiteral("importedMnfBodies"), id, existingBindingId < 0);
                dlg.accept();
            });
            dlg.exec();
        };

        openMotionModeInspector(host, rec.extDoc, {preview}, fileTitle, openBindDialog);
    }
}
