#include "MotionModeInspectorDialog.h"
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
#include <QPushButton>
#include <QSignalBlocker>
#include <QSlider>
#include <QSplitter>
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
            if (kind == QLatin1String("FixedInterface"))
                return QStringLiteral("固定接口模态基（Craig-Bampton 附着区夹持）");
            if (kind == QLatin1String("FreeBody"))
                return QStringLiteral("自由体模态基");
            if (kind == QLatin1String("MNF"))
                return QStringLiteral("外部 MNF 模态中性文件基");
            return kind;
        }
    } // namespace

    QDialog* openMotionModeInspector(QWidget* parent,
                                     const MotionOcc::NativeMotionDocument& document,
                                     const std::vector<MotionOcc::RigidFlexResult>& results,
                                     const QString& importedTitle,
                                     std::function<void()> onBindMnf)
    {
        auto* dialog = new MechMainWindow::mFramelessDialog(motionDialogParent(parent));
        dialog->setAttribute(Qt::WA_DeleteOnClose);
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
            QDoubleSpinBox* ampSpin = nullptr;
            QDoubleSpinBox* speedSpin = nullptr;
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
        if (!importedTitle.isEmpty()) {
            state->bodyCombo->addItem(importedTitle);
        } else {
            for (const auto& r : state->list) {
                const QString col = r.modalBasis.kind == "MNF" ? QStringLiteral("importedMnfBodies") : QStringLiteral("autoFlexBodies");
                const QString nm = state->doc.entity(col, r.flexId).value("name").toString(QStringLiteral("柔性体"));
                state->bodyCombo->addItem(nm);
            }
        }
        leftLayout->addWidget(state->bodyCombo);

        state->descLbl = new QLabel(leftPane);
        state->descLbl->setWordWrap(true);
        leftLayout->addWidget(state->descLbl);

        state->freqTable = new QTableWidget(0, 3, leftPane);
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
        state->ampSpin = new QDoubleSpinBox(leftPane);
        state->ampSpin->setButtonSymbols(QAbstractSpinBox::NoButtons);
        state->ampSpin->setDecimals(4);
        state->ampSpin->setRange(0.0, 1e6);
        state->ampSpin->setSuffix(QStringLiteral(" mm"));
        form->addRow(new PanelLabel(QStringLiteral("峰值幅值:")), state->ampSpin);

        state->speedSpin = new QDoubleSpinBox(leftPane);
        state->speedSpin->setButtonSymbols(QAbstractSpinBox::NoButtons);
        state->speedSpin->setRange(0.05, 5.0);
        state->speedSpin->setValue(0.6);
        state->speedSpin->setSuffix(QStringLiteral(" Hz"));
        form->addRow(new PanelLabel(QStringLiteral("动画频率:")), state->speedSpin);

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
            if (!MotionOcc::sampleFlexMode(*res, modeRow, state->ampSpin->value(),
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
                                          .arg(dispMode).arg(sample.frequencyHz, 0, 'g', 8).arg(state->ampSpin->value(), 0, 'g', 5));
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
                const QSignalBlocker b1(state->ampSpin);
                state->ampSpin->setMaximum(std::max(10.0, span * 2.0));
                state->ampSpin->setValue(std::max(1e-4, span * 0.06));
            }

            const auto& basis = res->modalBasis;
            state->descLbl->setText(QStringLiteral("%1 · 节点 %2 个 · 共 %3 阶模态")
                                        .arg(basisKindLabel(basis.kind))
                                        .arg(res->referenceNodes.size() / 3)
                                        .arg(basis.frequenciesHz.size()));

            {
                const QSignalBlocker bf(state->freqTable);
                state->freqTable->setRowCount(static_cast<int>(basis.frequenciesHz.size()));
                for (int m = 0; m < state->freqTable->rowCount(); ++m) {
                    const double f = basis.frequenciesHz[std::size_t(m)];
                    const int modeId = std::size_t(m) < basis.sourceModeIds.size() ? basis.sourceModeIds[std::size_t(m)] : (m + 1);
                    state->freqTable->setItem(m, 0, new QTableWidgetItem(QString::number(modeId)));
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
        QObject::connect(state->ampSpin, qOverload<double>(&QDoubleSpinBox::valueChanged), dialog, [redraw](double) { redraw(); });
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
            state->phaseSlider->setValue(int(1000.0 * std::cos(2.0 * pi * state->speedSpin->value() * state->clock.elapsed() / 1000.0)));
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

    void inspectAutoFlexModesInteractive(QWidget* parent, int flexId)
    {
        if (!getCVM || !getCVM->getModelData())
            return;
        ModelData::mModelData* model = getCVM->getModelData();
        auto& rec = mxMotionRecord(model);
        syncRecordToDocument(model, rec);

        std::vector<int> targetIds;
        if (flexId >= 0) {
            targetIds.push_back(flexId);
        } else {
            for (int id : rec.autoFlexes.getAllIDs())
                targetIds.push_back(id);
        }
        if (targetIds.empty()) {
            MechMainWindow::mFramelessMessageBox::information(motionDialogParent(parent),
                                                              QStringLiteral("模态检查"),
                                                              QStringLiteral("当前模型尚未定义自动柔性体。"));
            return;
        }

        std::vector<MotionOcc::RigidFlexResult> computed;
        for (int id : targetIds) {
            MotionOcc::NativeMotionInput input;
            QString err;
            if (!prepareSingleAutoFlexInput(model, rec, id, input, err, [](const QString& m) {
                    emit MxFunctions::mGlobalSignals::getInstance()->outputMessageSig(m, false);
                })) {
                MechMainWindow::mFramelessMessageBox::warning(motionDialogParent(parent), QStringLiteral("模态检查失败"), err);
                return;
            }
            MotionOcc::RigidFlexResult modeRes;
            if (MotionOcc::inspectNativeFlexModes(input, id, modeRes, err) != MotionOcc::SolveStatus::Completed) {
                MechMainWindow::mFramelessMessageBox::warning(motionDialogParent(parent), QStringLiteral("模态求解失败"), err);
                return;
            }
            rec.inspectedModes[id] = modeRes;
            computed.push_back(std::move(modeRes));
        }

        openMotionModeInspector(parent, rec.extDoc, computed);
    }

    void importAndBindMnfInteractive(QWidget* parent, const QString& requestedPath, int existingBindingId)
    {
        QWidget* host = motionDialogParent(parent);
        if (!getCVM || !getCVM->getModelData())
            return;
        ModelData::mModelData* model = getCVM->getModelData();
        auto& rec = mxMotionRecord(model);
        syncRecordToDocument(model, rec);

        QString chosen = requestedPath;
        if (chosen.isEmpty() && existingBindingId >= 0) {
            const auto prev = rec.extDoc.entity("importedMnfBodies", existingBindingId);
            if (!prev.isEmpty())
                chosen = rec.extDoc.assetPath(prev.value("mnfFile").toString());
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
        if (!MotionOcc::readMnfModePreview(absPath, preview, err)) {
            MechMainWindow::mFramelessMessageBox::warning(host, QStringLiteral("读取 MNF 失败"), err);
            return;
        }

        const QString fileTitle = QFileInfo(absPath).fileName();
        auto openBindDialog = [host, model, absPath, preview, fileTitle, existingBindingId]() {
            auto& record = mxMotionRecord(model);
            syncRecordToDocument(model, record);
            const auto previous = existingBindingId >= 0 ? record.extDoc.entity("importedMnfBodies", existingBindingId) : QJsonObject{};

            MechMainWindow::mFramelessDialog dlg(host);
            dlg.setWindowTitle(QStringLiteral("绑定 MNF 柔性体到运动体 · %1").arg(fileTitle));
            dlg.resize(760, 520);
            auto* root = new QVBoxLayout();
            auto* form = new QFormLayout();

            auto* bodyCombo = new QComboBox(&dlg);
            for (const auto& v : record.extDoc.collection("bodies")) {
                const auto b = v.toObject();
                if (!b.value("isFixed").toBool())
                    bodyCombo->addItem(b.value("name").toString(), b.value("id").toInt());
            }
            if (bodyCombo->count() == 0) {
                MechMainWindow::mFramelessMessageBox::warning(host, QStringLiteral("绑定 MNF"), QStringLiteral("当前没有可绑定的活动运动体，请先创建运动体与转动副。"));
                return;
            }
            const int prevBody = previous.value("targetBodyId").toInt(-1);
            if (int idx = bodyCombo->findData(prevBody); idx >= 0)
                bodyCombo->setCurrentIndex(idx);
            form->addRow(new PanelLabel(QStringLiteral("目标运动体:")), bodyCombo);

            auto makeVec3Spins = [&](const QJsonArray& initArr, double limit) {
                auto* w = new QWidget(&dlg);
                auto* h = new QHBoxLayout(w);
                h->setContentsMargins(0, 0, 0, 0);
                std::array<QDoubleSpinBox*, 3> s{};
                for (int i = 0; i < 3; ++i) {
                    s[i] = new QDoubleSpinBox(w);
                    s[i]->setButtonSymbols(QAbstractSpinBox::NoButtons);
                    s[i]->setDecimals(4);
                    s[i]->setRange(-limit, limit);
                    s[i]->setValue(i < initArr.size() ? initArr[i].toDouble() : 0.0);
                    h->addWidget(s[i]);
                }
                return std::make_pair(w, s);
            };
            auto transRow = makeVec3Spins(previous.value("referenceTranslationMm").toArray(), 1e8);
            auto eulerRow = makeVec3Spins(previous.value("referenceEuler321Deg").toArray(), 360.0);
            form->addRow(new PanelLabel(QStringLiteral("原点偏移(mm):")), transRow.first);
            form->addRow(new PanelLabel(QStringLiteral("欧拉角(°):")), eulerRow.first);

            auto* quadChk = new QCheckBox(QStringLiteral("启用二阶速度惯性耦合不变量 (INVAR5/9)"), &dlg);
            quadChk->setChecked(previous.value("quadraticInvariants").toBool(false));
            form->addRow(new PanelLabel(QStringLiteral("惯性耦合:")), quadChk);

            auto* dampSpin = new QDoubleSpinBox(&dlg);
            dampSpin->setButtonSymbols(QAbstractSpinBox::NoButtons);
            dampSpin->setDecimals(4);
            dampSpin->setRange(0.0, 2.0);
            dampSpin->setValue(previous.value("modalDampingRatio").toDouble(0.02));
            form->addRow(new PanelLabel(QStringLiteral("模态阻尼比:")), dampSpin);
            root->addLayout(form);

            auto* table = new QTableWidget(0, 3, &dlg);
            table->setHorizontalHeaderLabels({QStringLiteral("关联转动副"), QStringLiteral("MNF 接口节点"), QStringLiteral("最近距离 (mm)")});
            table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
            table->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
            table->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
            table->verticalHeader()->hide();
            root->addWidget(table, 1);

            const auto storedMap = previous.value("jointBindings").toObject();
            const auto refreshTable = [&]() {
                table->setRowCount(0);
                const int selBody = bodyCombo->currentData().isValid() ? bodyCombo->currentData().toInt() : -1;
                const std::array<double, 3> tr{transRow.second[0]->value(), transRow.second[1]->value(), transRow.second[2]->value()};
                const std::array<double, 3> eu{eulerRow.second[0]->value(), eulerRow.second[1]->value(), eulerRow.second[2]->value()};
                for (const auto& jv : record.extDoc.collection("joints")) {
                    const auto j = jv.toObject();
                    if (j.value("actionBodyId").toInt(-1) != selBody && j.value("baseBodyId").toInt(-1) != selBody)
                        continue;
                    if (j.value("jointType").toString() != QLatin1String("Revolute"))
                        continue;
                    const int jid = j.value("id").toInt();
                    const auto orig = j.value("origin").toObject();
                    const std::array<double, 3> pivot{orig.value("x").toDouble(), orig.value("y").toDouble(), orig.value("z").toDouble()};
                    const auto match = MotionOcc::matchMnfInterfaceNodes(preview, tr, eu, pivot);

                    const int row = table->rowCount();
                    table->insertRow(row);
                    auto* jItem = new QTableWidgetItem(j.value("name").toString());
                    jItem->setData(Qt::UserRole, jid);
                    table->setItem(row, 0, jItem);

                    auto* nodeCombo = new QComboBox(table);
                    for (const auto& cand : match.candidates) {
                        nodeCombo->addItem(QStringLiteral("节点 %1 (距离 %2 mm)").arg(cand.nodeId).arg(cand.distanceMm, 0, 'g', 4),
                                           cand.nodeId);
                    }
                    const int savedNode = storedMap.value(QString::number(jid)).toInt(-1);
                    if (int found = nodeCombo->findData(savedNode); found >= 0)
                        nodeCombo->setCurrentIndex(found);
                    table->setCellWidget(row, 1, nodeCombo);

                    const double dist = match.candidates.empty() ? 0.0 : match.candidates.front().distanceMm;
                    table->setItem(row, 2, new QTableWidgetItem(QString::number(dist, 'g', 5)));
                }
            };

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
                if (table->rowCount() == 0) {
                    MechMainWindow::mFramelessMessageBox::warning(&dlg, QStringLiteral("绑定 MNF"), QStringLiteral("所选运动体没有关联的转动副可供接口绑定。"));
                    return;
                }
                QJsonObject bindings;
                for (int r = 0; r < table->rowCount(); ++r) {
                    auto* cb = qobject_cast<QComboBox*>(table->cellWidget(r, 1));
                    if (!cb || !cb->currentData().isValid()) {
                        MechMainWindow::mFramelessMessageBox::warning(&dlg, QStringLiteral("绑定 MNF"), QStringLiteral("请为所有转动副选择 MNF 接口节点。"));
                        return;
                    }
                    bindings.insert(QString::number(table->item(r, 0)->data(Qt::UserRole).toInt()), cb->currentData().toInt());
                }

                const int id = existingBindingId >= 0 ? existingBindingId : nextExtendedEntityId(record.extDoc, QStringLiteral("importedMnfBodies"));
                // 将 MNF 文件字节嵌入工程缓存，确保保存 .mxcae 后跨机器可直接求解
                QFile mnfFile(absPath);
                QString storedFileRef = absPath;
                if (mnfFile.open(QIODevice::ReadOnly)) {
                    const QString assetName = QStringLiteral("mnf_%1_%2").arg(id).arg(fileTitle);
                    record.embeddedAssets.insert(assetName, mnfFile.readAll());
                    mnfFile.close();
                    if (!record.extDoc.projectAssetDirectory)
                        record.extDoc.projectAssetDirectory = std::make_shared<QTemporaryDir>();
                    if (record.extDoc.projectAssetDirectory->isValid()) {
                        QFile outAsset(QDir(record.extDoc.projectAssetDirectory->path()).filePath(assetName));
                        if (outAsset.open(QIODevice::WriteOnly)) {
                            outAsset.write(record.embeddedAssets.value(assetName));
                            outAsset.close();
                            record.extDoc.projectAssetNames.insert(assetName);
                            storedFileRef = assetName;
                        }
                    }
                }

                QString baseName = previous.value("name").toString(QFileInfo(fileTitle).completeBaseName()).trimmed();
                if (baseName.isEmpty())
                    baseName = QStringLiteral("MNF柔性体");
                QString finalName = baseName;
                if (existingBindingId < 0) {
                    QSet<QString> used;
                    for (const auto& item : record.extDoc.collection(QStringLiteral("importedMnfBodies")))
                        used.insert(item.toObject().value("name").toString().trimmed());
                    int idx = 2;
                    while (used.contains(finalName))
                        finalName = QStringLiteral("%1_%2").arg(baseName).arg(idx++);
                }

                QJsonObject row = previous;
                row["id"] = id;
                row["name"] = finalName;
                row["enabled"] = true;
                row["targetBodyId"] = bodyCombo->currentData().toInt();
                row["mnfFile"] = storedFileRef;
                row["jointBindings"] = bindings;
                row["referenceTranslationMm"] = QJsonArray{transRow.second[0]->value(), transRow.second[1]->value(), transRow.second[2]->value()};
                row["referenceEuler321Deg"] = QJsonArray{eulerRow.second[0]->value(), eulerRow.second[1]->value(), eulerRow.second[2]->value()};
                row["quadraticInvariants"] = quadChk->isChecked();
                row["useCustomModalDamping"] = true;
                row["modalDampingRatio"] = dampSpin->value();

                upsertExtendedEntity(model, record, QStringLiteral("importedMnfBodies"), row);
                emit MotionWorkbenchSignals::instance()->createUpdateExtendedEntitySig(
                    QStringLiteral("importedMnfBodies"), id, existingBindingId < 0);
                dlg.accept();
            });
            dlg.exec();
        };

        openMotionModeInspector(host, rec.extDoc, {preview}, fileTitle, openBindDialog);
    }
}
