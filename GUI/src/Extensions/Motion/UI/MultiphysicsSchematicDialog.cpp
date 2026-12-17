#include "MultiphysicsSchematicDialog.h"
#include "ThemeManager.h"
#include "UiMetrics.h"
#include "UiPalette.h"

#include <QAbstractButton>
#include <QApplication>
#include <QDrag>
#include <QDragEnterEvent>
#include <QDragLeaveEvent>
#include <QDragMoveEvent>
#include <QDropEvent>
#include <QFileDialog>
#include <QFont>
#include <QFontMetrics>
#include <QFrame>
#include <QGraphicsItem>
#include <QGraphicsPathItem>
#include <QGraphicsScene>
#include <QGraphicsSceneHoverEvent>
#include <QGraphicsSceneMouseEvent>
#include <QGraphicsView>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QIcon>
#include <QJsonArray>
#include <QJsonDocument>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QMimeData>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPixmap>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QShowEvent>
#include <QSignalBlocker>
#include <QSlider>
#include <QTimer>
#include <QVBoxLayout>
#include <QWheelEvent>

#include <algorithm>
#include <cmath>
#include <map>
#include <set>
#include <tuple>

namespace MotionOcc {
namespace {

struct PinSpec {
    QString key; // "node", "portANodeId", "portBNodeId", "portPNodeId", "portTNodeId", "suctionNodeId", "deliveryNodeId", "targetNodeId", "actuatorEndpoint", "inletNodeId", "outletNodeId", "dcOut", "supplyId", "acOut", "inverterId"
    QString label;
    QPointF localPos;
    bool isHydNode = false;
    bool isSupplyOut = false;
    bool isInverterDcIn = false;
    bool isInverterAcOut = false;
    bool isActuatorAcIn = false;
    bool isPortConnActuatorEnd = false;
};

struct BlockKey {
    QString collection;
    int id = -1;
    bool operator<(const BlockKey& o) const {
        return collection != o.collection ? collection < o.collection : id < o.id;
    }
    bool operator==(const BlockKey& o) const {
        return collection == o.collection && id == o.id;
    }
    bool operator!=(const BlockKey& o) const {
        return !(*this == o);
    }
};

QString blockTypeTitle(const QString& col, const QJsonObject& row)
{
    if (col == "hydraulicNodes") {
        const QString t = row.value("nodeType").toString("Chamber");
        return t == "Tank" ? QStringLiteral("油箱") : t == "PressureSource" ? QStringLiteral("压力源") : QStringLiteral("液压容腔");
    }
    if (col == "hydraulicComponents") {
        static const QMap<QString, QString> m{
            {"Pump", QStringLiteral("定量泵")}, {"FlowSource", QStringLiteral("流量源")},
            {"DirectionalValve", QStringLiteral("换向阀")}, {"ServoValve", QStringLiteral("电液伺服阀")},
            {"ReliefValve", QStringLiteral("溢流阀")}, {"PressureReducingValve", QStringLiteral("减压阀")},
            {"SequenceValve", QStringLiteral("顺序阀")}, {"CheckValve", QStringLiteral("单向阀")},
            {"ThrottleValve", QStringLiteral("节流阀")}, {"Pipe", QStringLiteral("液压管路")},
            {"Filter", QStringLiteral("过滤器")}, {"Accumulator", QStringLiteral("蓄能器")},
            {"PortConnection", QStringLiteral("端口连接")}};
        return m.value(row.value("componentType").toString(), QStringLiteral("液压元件"));
    }
    if (col == "hydraulicCylinders") return QStringLiteral("液压缸");
    if (col == "hydraulicMotors") return QStringLiteral("液压马达");
    if (col == "powerSupplies") return QStringLiteral("直流电源");
    if (col == "inverters") return QStringLiteral("伺服逆变器");
    if (col == "electricMotors") return QStringLiteral("伺服电机");
    if (col == "ehaActuators") return QStringLiteral("EHA作动器");
    if (col == "emaActuators") return QStringLiteral("EMA作动器");
    return col;
}

QString formatPortConnDetail(const NativeMotionDocument& doc, const QJsonObject& row)
{
    const int nid = row.value("targetNodeId").toInt(-1);
    const QString nodeName = nid >= 0
        ? doc.entity("hydraulicNodes", nid).value("name").toString(QStringLiteral("节点#%1").arg(nid))
        : QStringLiteral("待选节点");
    const QString actType = row.value("actuatorType").toString("Cylinder");
    const QString actCol = actType == "Motor" ? QStringLiteral("hydraulicMotors") : QStringLiteral("hydraulicCylinders");
    const int aid = row.value("actuatorId").toInt(-1);
    const QString port = row.value("actuatorPort").toString("A");
    const QString actName = aid >= 0
        ? doc.entity(actCol, aid).value("name").toString(QStringLiteral("执行器#%1").arg(aid)) + QStringLiteral(".") + port
        : QStringLiteral("待选油口");
    return QStringLiteral("%1 ⇄ %2").arg(nodeName, actName);
}

double sampleChannel(const RigidResult* res, const QString& col, int id, const QString& var, int frameIdx, bool* ok = nullptr)
{
    if (ok) *ok = false;
    if (!res || frameIdx < 0 || std::size_t(frameIdx) >= res->frames.size()) return 0.0;
    for (const auto& ch : res->channels) {
        if (ch.sourceType == col && ch.sourceId == id && ch.variable == var && ch.components == 1
            && std::size_t(frameIdx) < ch.values.size()) {
            if (ok) *ok = true;
            return ch.values[std::size_t(frameIdx)];
        }
    }
    return 0.0;
}

QString formatTelemetryBadge(const RigidResult* res, const QString& col, int id, int frameIdx)
{
    if (!res || res->frames.empty()) return {};
    bool ok1 = false, ok2 = false;
    if (col == "hydraulicNodes") {
        const double p = sampleChannel(res, col, id, QStringLiteral("Pressure"), frameIdx, &ok1);
        const double q = sampleChannel(res, col, id, QStringLiteral("NetFlow"), frameIdx, &ok2);
        if (ok1) return QStringLiteral("%1 MPa · %2 L/min").arg(p, 0, 'f', 2).arg(ok2 ? q : 0.0, 0, 'f', 1);
    } else if (col == "hydraulicComponents") {
        const double q = sampleChannel(res, col, id, QStringLiteral("Flow"), frameIdx, &ok1);
        const double gp = sampleChannel(res, col, id, QStringLiteral("GasPressure"), frameIdx, &ok2);
        if (ok2) return QStringLiteral("%1 MPa · %2 L/min").arg(gp, 0, 'f', 2).arg(q, 0, 'f', 1);
        const double dp = sampleChannel(res, col, id, QStringLiteral("DeltaPressure"), frameIdx, &ok2);
        if (ok1) return QStringLiteral("%1 L/min · Δ%2 MPa").arg(q, 0, 'f', 1).arg(dp, 0, 'f', 2);
    } else if (col == "hydraulicCylinders") {
        const double s = sampleChannel(res, col, id, QStringLiteral("Stroke"), frameIdx, &ok1);
        const double f = sampleChannel(res, col, id, QStringLiteral("Force"), frameIdx, &ok2);
        if (ok1) return QStringLiteral("%1 mm · %2 N").arg(s, 0, 'f', 1).arg(f, 0, 'f', 0);
    } else if (col == "hydraulicMotors") {
        const double n = sampleChannel(res, col, id, QStringLiteral("Speed"), frameIdx, &ok1);
        const double t = sampleChannel(res, col, id, QStringLiteral("Torque"), frameIdx, &ok2);
        if (ok1) return QStringLiteral("%1 rpm · %2 N·m").arg(n, 0, 'f', 1).arg(t * 1e-3, 0, 'f', 1);
    } else if (col == "powerSupplies") {
        const double v = sampleChannel(res, col, id, QStringLiteral("BusVoltage"), frameIdx, &ok1);
        const double i = sampleChannel(res, col, id, QStringLiteral("SourceCurrent"), frameIdx, &ok2);
        if (ok1) return QStringLiteral("%1 V · %2 A").arg(v, 0, 'f', 1).arg(i, 0, 'f', 1);
    } else if (col == "inverters") {
        const double v = sampleChannel(res, col, id, QStringLiteral("OutputVoltage"), frameIdx, &ok1);
        const double i = sampleChannel(res, col, id, QStringLiteral("PhaseCurrent"), frameIdx, &ok2);
        if (ok1) return QStringLiteral("%1 V · %2 A").arg(v, 0, 'f', 1).arg(i, 0, 'f', 1);
    } else if (col == "electricMotors") {
        const double n = sampleChannel(res, col, id, QStringLiteral("Speed"), frameIdx, &ok1);
        const double i = sampleChannel(res, col, id, QStringLiteral("Current"), frameIdx, &ok2);
        if (ok1) return QStringLiteral("%1 rpm · %2 A").arg(n, 0, 'f', 1).arg(i, 0, 'f', 1);
    } else if (col == "ehaActuators" || col == "emaActuators") {
        const double s = sampleChannel(res, col, id, QStringLiteral("Stroke"), frameIdx, &ok1);
        const double i = sampleChannel(res, col, id, QStringLiteral("Current"), frameIdx, &ok2);
        if (ok1) return QStringLiteral("%1 mm · %2 A").arg(s, 0, 'f', 1).arg(i, 0, 'f', 1);
    }
    return {};
}

QFont makeSchematicFont(int pixelSize, bool bold = false)
{
    QFont font(MxFunctions::UiMetrics::uiFontFamily());
    font.setPixelSize(pixelSize);
    font.setWeight(bold ? QFont::Bold : QFont::Normal);
    font.setStyleStrategy(static_cast<QFont::StyleStrategy>(QFont::PreferAntialias | QFont::PreferQuality));
    font.setHintingPreference(QFont::PreferNoHinting);
    return font;
}

QPainterPath makeCubicWirePath(const QPointF& p1, const QPointF& p2)
{
    QPainterPath path(p1);
    const double dx = std::max(36.0, std::abs(p2.x() - p1.x()) * 0.45);
    path.cubicTo(QPointF(p1.x() + (p2.x() >= p1.x() ? dx : -dx), p1.y()),
                 QPointF(p2.x() - (p2.x() >= p1.x() ? dx : -dx), p2.y()),
                 p2);
    return path;
}

// 将正交折线点序列转换为带圆角过渡的平滑工程原理图路径
QPainterPath buildRoundedOrthogonalPath(const QVector<QPointF>& rawPts, double cornerRadius = 8.0)
{
    QVector<QPointF> pts;
    pts.reserve(rawPts.size());
    for (const QPointF& p : rawPts) {
        if (pts.isEmpty() || QLineF(pts.back(), p).length() > 0.8) pts.push_back(p);
    }
    // 剔除共线冗余中间点
    for (int i = 1; i + 1 < pts.size();) {
        const QPointF d1 = pts[i] - pts[i - 1];
        const QPointF d2 = pts[i + 1] - pts[i];
        const bool sameHoriz = std::abs(d1.y()) < 0.8 && std::abs(d2.y()) < 0.8 && (d1.x() * d2.x() >= 0.0);
        const bool sameVert = std::abs(d1.x()) < 0.8 && std::abs(d2.x()) < 0.8 && (d1.y() * d2.y() >= 0.0);
        if (sameHoriz || sameVert) pts.removeAt(i);
        else ++i;
    }
    QPainterPath path;
    if (pts.isEmpty()) return path;
    path.moveTo(pts.front());
    if (pts.size() == 2) {
        path.lineTo(pts.back());
        return path;
    }
    for (int i = 1; i + 1 < pts.size(); ++i) {
        const QPointF prev = pts[i - 1];
        const QPointF curr = pts[i];
        const QPointF next = pts[i + 1];
        const QLineF inSeg(curr, prev);
        const QLineF outSeg(curr, next);
        const double r = std::min({cornerRadius, inSeg.length() * 0.45, outSeg.length() * 0.45});
        if (r < 1.2) {
            path.lineTo(curr);
            continue;
        }
        const QPointF enterPt = curr + (prev - curr) * (r / inSeg.length());
        const QPointF leavePt = curr + (next - curr) * (r / outSeg.length());
        path.lineTo(enterPt);
        path.quadTo(curr, leavePt);
    }
    path.lineTo(pts.back());
    return path;
}

enum class WireRouteKind {
    Standard,        // 常规前向或支路正交连接
    TankReturnBottom,// 回油母线（经下方水平通道直入油箱底边）
    TankReturnLeft,  // 跨层回油母线（经最底部回油总管与左侧垂直走廊汇入油箱左边）
    TierWrap         // 跨行级联（上一行末端经行间水平走廊接入下一行首端）
};

QPainterPath makeOrthogonalWirePath(const QPointF& p1, const QPointF& dir1,
                                    const QPointF& p2, const QPointF& dir2,
                                    WireRouteKind kind = WireRouteKind::Standard,
                                    double channelY = 0.0,
                                    double auxX = 0.0,
                                    double busFraction = 0.5)
{
    constexpr double stub = 18.0;
    QVector<QPointF> pts;
    pts.push_back(p1);

    if (kind == WireRouteKind::TankReturnBottom) {
        const QPointF s1 = p1 + dir1 * stub;
        pts.push_back(s1);
        pts.push_back(QPointF(s1.x(), channelY));
        pts.push_back(QPointF(p2.x(), channelY));
        pts.push_back(p2);
        return buildRoundedOrthogonalPath(pts, 8.0);
    }

    if (kind == WireRouteKind::TankReturnLeft) {
        const QPointF s1 = p1 + dir1 * stub;
        pts.push_back(s1);
        pts.push_back(QPointF(s1.x(), channelY));
        pts.push_back(QPointF(auxX, channelY));
        pts.push_back(QPointF(auxX, p2.y()));
        pts.push_back(p2);
        return buildRoundedOrthogonalPath(pts, 8.0);
    }

    if (kind == WireRouteKind::TierWrap) {
        const QPointF s1 = p1 + dir1 * 24.0;
        const QPointF s2 = p2 + dir2 * 24.0;
        pts.push_back(s1);
        pts.push_back(QPointF(s1.x(), channelY));
        pts.push_back(QPointF(s2.x(), channelY));
        pts.push_back(s2);
        pts.push_back(p2);
        return buildRoundedOrthogonalPath(pts, 9.0);
    }

    // 垂直支路（如蓄能器底部直连母管顶部）
    if (std::abs(dir1.y()) > 0.5 && std::abs(dir2.y()) > 0.5) {
        if (std::abs(p1.x() - p2.x()) < 1.5 && (p2.y() - p1.y()) * dir1.y() > 0.0) {
            pts.push_back(p2);
            return buildRoundedOrthogonalPath(pts);
        }
        const double midY = 0.5 * (p1.y() + p2.y());
        pts.push_back(QPointF(p1.x(), midY));
        pts.push_back(QPointF(p2.x(), midY));
        pts.push_back(p2);
        return buildRoundedOrthogonalPath(pts);
    }

    // 一端水平、另一端垂直（如溢流阀左入油口接上方高压母管底部，或油箱底部接支路）
    if (std::abs(dir1.x()) > 0.5 && std::abs(dir2.y()) > 0.5) {
        const QPointF s1 = p1 + dir1 * stub;
        const QPointF s2 = p2 + dir2 * stub;
        if ((p2.x() - p1.x()) * dir1.x() > stub && (p1.y() - p2.y()) * dir2.y() > stub) {
            pts.push_back(QPointF(p2.x(), p1.y()));
        } else {
            pts.push_back(s1);
            pts.push_back(QPointF(s1.x(), s2.y()));
            pts.push_back(s2);
        }
        pts.push_back(p2);
        return buildRoundedOrthogonalPath(pts);
    }
    if (std::abs(dir1.y()) > 0.5 && std::abs(dir2.x()) > 0.5) {
        const QPointF s1 = p1 + dir1 * stub;
        const QPointF s2 = p2 + dir2 * stub;
        if ((p1.x() - p2.x()) * dir2.x() > stub && (p2.y() - p1.y()) * dir1.y() > stub) {
            pts.push_back(QPointF(p1.x(), p2.y()));
        } else {
            pts.push_back(s1);
            pts.push_back(QPointF(s2.x(), s1.y()));
            pts.push_back(s2);
        }
        pts.push_back(p2);
        return buildRoundedOrthogonalPath(pts);
    }

    // 标准水平对水平端口连接
    if (dir1.x() > 0.5 && dir2.x() < -0.5) {
        if (p2.x() >= p1.x() + 14.0) {
            if (std::abs(p1.y() - p2.y()) < 1.5) {
                pts.push_back(p2);
            } else {
                const double midX = p1.x() + std::clamp(busFraction, 0.25, 0.75) * (p2.x() - p1.x());
                pts.push_back(QPointF(midX, p1.y()));
                pts.push_back(QPointF(midX, p2.y()));
                pts.push_back(p2);
            }
            return buildRoundedOrthogonalPath(pts);
        }
        // 目标位于源左侧时自动上下绕行避开自身卡片
        const QPointF s1 = p1 + dir1 * stub;
        const QPointF s2 = p2 + dir2 * stub;
        const double detourY = (p2.y() >= p1.y()) ? (std::max(p1.y(), p2.y()) + 62.0)
                                                  : (std::min(p1.y(), p2.y()) - 62.0);
        pts.push_back(s1);
        pts.push_back(QPointF(s1.x(), detourY));
        pts.push_back(QPointF(s2.x(), detourY));
        pts.push_back(s2);
        pts.push_back(p2);
        return buildRoundedOrthogonalPath(pts);
    }

    // 反向水平连接（右→左）或同侧端口连接
    if (dir1.x() < -0.5 && dir2.x() > 0.5 && p2.x() <= p1.x() - 14.0) {
        if (std::abs(p1.y() - p2.y()) < 1.5) {
            pts.push_back(p2);
        } else {
            const double midX = 0.5 * (p1.x() + p2.x());
            pts.push_back(QPointF(midX, p1.y()));
            pts.push_back(QPointF(midX, p2.y()));
            pts.push_back(p2);
        }
        return buildRoundedOrthogonalPath(pts);
    }

    const QPointF s1 = p1 + dir1 * stub;
    const QPointF s2 = p2 + dir2 * stub;
    const double midY = 0.5 * (s1.y() + s2.y());
    pts.push_back(s1);
    pts.push_back(QPointF(s1.x(), midY));
    pts.push_back(QPointF(s2.x(), midY));
    pts.push_back(s2);
    pts.push_back(p2);
    return buildRoundedOrthogonalPath(pts);
}

constexpr const char* kSchematicMimeType = "application/x-mxmotion-schem-item";

QString extractSubType(const QString& col, const QJsonObject& row)
{
    if (col == "hydraulicNodes") return row.value("nodeType").toString("Chamber");
    if (col == "hydraulicComponents") return row.value("componentType").toString("ReliefValve");
    return {};
}

QString formatEntityBrief(const QString& col, const QJsonObject& row)
{
    const QString typeName = blockTypeTitle(col, row);
    const QString name = row.value("name").toString().trimmed();
    if (name.isEmpty()) return typeName;
    if (name.startsWith(typeName) || name.contains(typeName)) return name;
    return QStringLiteral("%1（%2）").arg(name, typeName);
}

void drawFilledArrow(QPainter* p, const QPointF& tip, const QPointF& dir, double len, double halfW, const QColor& color)
{
    const double norm = std::hypot(dir.x(), dir.y());
    if (norm < 1e-6) return;
    const QPointF u(dir.x() / norm, dir.y() / norm);
    const QPointF n(-u.y(), u.x());
    const QPointF base = tip - u * len;
    QPolygonF poly;
    poly << tip << (base + n * halfW) << (base - n * halfW);
    p->save();
    p->setPen(Qt::NoPen);
    p->setBrush(color);
    p->drawPolygon(poly);
    p->restore();
}

void drawIsoSpring(QPainter* p, const QPointF& a, const QPointF& b, double amp, int halfWaves, const QPen& pen)
{
    const QPointF d = b - a;
    const double len = std::hypot(d.x(), d.y());
    if (len < 1e-3 || halfWaves < 2) return;
    const QPointF u(d.x() / len, d.y() / len);
    const QPointF n(-u.y(), u.x());
    QPainterPath path(a);
    for (int i = 0; i < halfWaves; ++i) {
        const double t = (double(i) + 0.5) / double(halfWaves);
        const double sign = (i % 2 == 0) ? 1.0 : -1.0;
        path.lineTo(a + u * (t * len) + n * (sign * amp));
    }
    path.lineTo(b);
    p->save();
    p->setPen(pen);
    p->setBrush(Qt::NoBrush);
    p->drawPath(path);
    p->restore();
}

// 绘制符合 ISO 1219-1 / IEC 60617 工程制图规范的矢量原理图符号（元件库图标、拖拽预览与画布图元共用）
void drawEngineeringSchematicSymbol(QPainter* p, const QRectF& rect,
                                    const QString& col, const QString& subType,
                                    bool darkTheme)
{
    p->save();
    p->setRenderHints(QPainter::Antialiasing | QPainter::TextAntialiasing, true);

    const bool isAcc = (col == "hydraulicComponents" && subType == "Accumulator");
    const double canonW = isAcc ? 48.0 : 80.0;
    const double canonH = 44.0;
    const double s = std::min(rect.width() / canonW, rect.height() / canonH);
    p->translate(rect.center());
    p->scale(s, s);

    const double invSqrt = 1.0 / std::sqrt(std::max(0.45, s));
    const double mainW = 1.55 * invSqrt;
    const double subW = 1.18 * invSqrt;

    const QColor ink = darkTheme ? QColor(226, 232, 240) : QColor(15, 23, 42);
    const QColor subInk = darkTheme ? QColor(148, 163, 184) : QColor(71, 85, 105);
    const QColor paper = darkTheme ? QColor(30, 41, 59) : QColor(255, 255, 255);
    const QColor hydBlue = darkTheme ? QColor(56, 189, 248) : QColor(3, 105, 161);
    const QColor hydRed = darkTheme ? QColor(248, 113, 113) : QColor(185, 28, 28);
    const QColor elecTeal = darkTheme ? QColor(52, 211, 153) : QColor(15, 118, 110);

    const QPen mainPen(ink, mainW, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
    const QPen subPen(subInk, subW, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
    QPen pilotRedPen(hydRed, subW, Qt::DashLine, Qt::RoundCap, Qt::RoundJoin);
    pilotRedPen.setDashPattern({3.0, 2.4});
    QPen pilotBluePen(hydBlue, subW, Qt::DashLine, Qt::RoundCap, Qt::RoundJoin);
    pilotBluePen.setDashPattern({3.0, 2.4});

    p->setPen(mainPen);
    p->setBrush(Qt::NoBrush);

    if (col == "hydraulicNodes") {
        if (subType == "Tank") {
            // ISO 1219 敞口油箱符号：U 形槽 + 液位线 + 液下回油管
            p->fillRect(QRectF(-20.0, 1.0, 40.0, 13.0),
                        darkTheme ? QColor(56, 189, 248, 46) : QColor(37, 99, 235, 30));
            p->setPen(QPen(hydBlue, subW));
            p->drawLine(QPointF(-20.0, 1.0), QPointF(20.0, 1.0));
            QPolygonF tri;
            tri << QPointF(10.0, -4.0) << QPointF(15.0, -4.0) << QPointF(12.5, 0.6);
            p->drawPolygon(tri);
            p->setPen(mainPen);
            QPainterPath uTank;
            uTank.moveTo(-21.0, -10.0);
            uTank.lineTo(-21.0, 14.0);
            uTank.lineTo(21.0, 14.0);
            uTank.lineTo(21.0, -10.0);
            p->drawPath(uTank);
            p->drawLine(QPointF(0.0, -18.0), QPointF(0.0, 8.0));
        } else if (subType == "PressureSource") {
            // ISO 恒压/定压油源符号
            p->drawLine(QPointF(-28.0, 0.0), QPointF(-13.5, 0.0));
            p->drawLine(QPointF(13.5, 0.0), QPointF(28.0, 0.0));
            p->setBrush(paper);
            p->drawEllipse(QPointF(0.0, 0.0), 13.5, 13.5);
            drawFilledArrow(p, QPointF(9.5, 0.0), QPointF(1.0, 0.0), 13.5, 6.2, hydRed);
        } else {
            // 液压容腔 / 汇流压力节点符号
            p->setPen(subPen);
            p->drawLine(QPointF(-30.0, 0.0), QPointF(30.0, 0.0));
            p->drawLine(QPointF(0.0, -15.0), QPointF(0.0, 15.0));
            p->setPen(QPen(hydBlue, mainW));
            p->setBrush(paper);
            p->drawRoundedRect(QRectF(-15.0, -8.5, 30.0, 17.0), 5.0, 5.0);
            p->setPen(Qt::NoPen);
            p->setBrush(hydBlue);
            p->drawEllipse(QPointF(0.0, 0.0), 3.6, 3.6);
        }
    } else if (col == "hydraulicComponents") {
        if (subType == "Pump") {
            // ISO 1219 定量液压泵：圆 + 向外实心三角 + 底部驱动轴双线
            p->drawLine(QPointF(-40.0, 0.0), QPointF(-15.5, 0.0));
            p->drawLine(QPointF(15.5, 0.0), QPointF(40.0, 0.0));
            p->setPen(subPen);
            p->drawLine(QPointF(-2.8, 15.0), QPointF(-2.8, 21.0));
            p->drawLine(QPointF(2.8, 15.0), QPointF(2.8, 21.0));
            p->setPen(mainPen);
            p->setBrush(paper);
            p->drawEllipse(QPointF(0.0, 0.0), 15.5, 15.5);
            drawFilledArrow(p, QPointF(15.0, 0.0), QPointF(1.0, 0.0), 8.8, 5.2, hydRed);
            p->setPen(QPen(subInk, subW));
            p->setBrush(Qt::NoBrush);
            p->drawArc(QRectF(-8.5, -8.5, 17.0, 17.0), 125 * 16, 110 * 16);
        } else if (subType == "FlowSource") {
            // ISO 流量源：圆 + 内部定流量椭圆计量环与流向箭头
            p->drawLine(QPointF(-40.0, 0.0), QPointF(-15.5, 0.0));
            p->drawLine(QPointF(15.5, 0.0), QPointF(40.0, 0.0));
            p->setBrush(paper);
            p->drawEllipse(QPointF(0.0, 0.0), 15.5, 15.5);
            p->setPen(QPen(hydBlue, mainW));
            p->drawLine(QPointF(-9.0, 0.0), QPointF(6.5, 0.0));
            p->drawLine(QPointF(-9.0, -5.5), QPointF(-9.0, 5.5));
            drawFilledArrow(p, QPointF(10.5, 0.0), QPointF(1.0, 0.0), 6.5, 3.8, hydBlue);
        } else if (subType == "CheckValve") {
            // ISO 1219 单向阀：90°锥形阀座 + 精密球芯 + 复位弹簧
            p->drawLine(QPointF(-40.0, 0.0), QPointF(-13.0, 0.0));
            p->drawLine(QPointF(17.0, 0.0), QPointF(40.0, 0.0));
            QPainterPath seat;
            seat.moveTo(-1.5, -11.0);
            seat.lineTo(-13.0, 0.0);
            seat.lineTo(-1.5, 11.0);
            p->setPen(QPen(ink, mainW * 1.08, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            p->drawPath(seat);
            p->setPen(mainPen);
            p->setBrush(paper);
            p->drawEllipse(QPointF(-3.2, 0.0), 6.2, 6.2);
            drawIsoSpring(p, QPointF(3.2, 0.0), QPointF(17.0, 0.0), 3.4, 5, subPen);
            p->setPen(mainPen);
            p->drawLine(QPointF(17.0, -6.5), QPointF(17.0, 6.5));
        } else if (subType == "ReliefValve" || subType == "SequenceValve") {
            // ISO 1219 溢流阀 / 顺序阀：常闭方框 + 偏置箭头 + 顶部调压弹簧 + 上游虚线先导感压路
            p->drawLine(QPointF(-40.0, 0.0), QPointF(-13.0, 0.0));
            p->drawLine(QPointF(13.0, 0.0), QPointF(40.0, 0.0));
            p->setBrush(paper);
            p->drawRect(QRectF(-13.0, -12.5, 26.0, 25.0));
            // 常闭偏置通路箭头
            p->setPen(QPen(ink, subW * 1.1));
            p->drawLine(QPointF(-13.0, 0.0), QPointF(-7.5, 0.0));
            p->drawLine(QPointF(-7.5, -3.2), QPointF(-7.5, 3.2));
            p->drawLine(QPointF(-8.5, 6.5), QPointF(8.0, 0.8));
            drawFilledArrow(p, QPointF(11.5, -0.3), QPointF(19.5, -6.8), 5.8, 2.8, ink);
            // 顶部调压弹簧
            drawIsoSpring(p, QPointF(0.0, -12.5), QPointF(0.0, -21.0), 3.4, 4, subPen);
            if (subType == "SequenceValve") {
                // 顺序阀弹簧腔外泄标识
                p->setPen(subPen);
                p->drawLine(QPointF(5.0, -15.5), QPointF(15.0, -15.5));
                p->drawLine(QPointF(15.0, -15.5), QPointF(15.0, -19.5));
            }
            // 上游先导感压虚线
            QPainterPath pilot;
            pilot.moveTo(-24.0, 0.0);
            pilot.lineTo(-24.0, 18.0);
            pilot.lineTo(0.0, 18.0);
            pilot.lineTo(0.0, 12.5);
            p->setPen(pilotRedPen);
            p->setBrush(Qt::NoBrush);
            p->drawPath(pilot);
        } else if (subType == "PressureReducingValve") {
            // ISO 1219 减压阀：常开方框 + 贯通箭头 + 顶部弹簧 + 下游虚线反馈感压路
            p->drawLine(QPointF(-40.0, 0.0), QPointF(-13.0, 0.0));
            p->drawLine(QPointF(13.0, 0.0), QPointF(40.0, 0.0));
            p->setBrush(paper);
            p->drawRect(QRectF(-13.0, -12.5, 26.0, 25.0));
            p->drawLine(QPointF(-12.0, 0.0), QPointF(7.5, 0.0));
            drawFilledArrow(p, QPointF(11.8, 0.0), QPointF(1.0, 0.0), 6.0, 2.9, hydBlue);
            drawIsoSpring(p, QPointF(0.0, -12.5), QPointF(0.0, -21.0), 3.4, 4, subPen);
            QPainterPath pilot;
            pilot.moveTo(24.0, 0.0);
            pilot.lineTo(24.0, 18.0);
            pilot.lineTo(0.0, 18.0);
            pilot.lineTo(0.0, 12.5);
            p->setPen(pilotBluePen);
            p->setBrush(Qt::NoBrush);
            p->drawPath(pilot);
        } else if (subType == "ThrottleValve") {
            // ISO 1219 可调式节流阀：贯通管道 + 对称双弧缩口 + 斜向调节箭头
            p->drawLine(QPointF(-40.0, 0.0), QPointF(40.0, 0.0));
            p->setPen(QPen(ink, mainW * 1.1));
            p->drawArc(QRectF(-15.0, -18.5, 30.0, 14.5), 205 * 16, 130 * 16);
            p->drawArc(QRectF(-15.0, 4.0, 30.0, 14.5), 25 * 16, 130 * 16);
            p->setPen(QPen(hydBlue, subW));
            p->drawLine(QPointF(-10.0, 13.5), QPointF(9.0, -11.5));
            drawFilledArrow(p, QPointF(11.5, -14.8), QPointF(19.0, -25.0), 5.6, 2.6, hydBlue);
        } else if (subType == "DirectionalValve" || subType == "ServoValve") {
            // ISO 1219 四通三位换向阀 / 电液比例伺服阀
            constexpr double boxTop = -12.0;
            constexpr double boxH = 24.0;
            constexpr double portY = 12.0;
            p->drawLine(QPointF(-40.0, -portY), QPointF(-27.0, -portY));
            p->drawLine(QPointF(-40.0, portY), QPointF(-27.0, portY));
            p->drawLine(QPointF(27.0, -portY), QPointF(40.0, -portY));
            p->drawLine(QPointF(27.0, portY), QPointF(40.0, portY));

            p->setBrush(paper);
            p->drawRect(QRectF(-27.0, boxTop, 54.0, boxH));
            p->drawLine(QPointF(-9.0, boxTop), QPointF(-9.0, boxTop + boxH));
            p->drawLine(QPointF(9.0, boxTop), QPointF(9.0, boxTop + boxH));

            // 左位：平行直通
            p->setPen(QPen(ink, subW));
            p->drawLine(QPointF(-25.0, -6.0), QPointF(-13.0, -6.0));
            drawFilledArrow(p, QPointF(-10.5, -6.0), QPointF(1.0, 0.0), 4.4, 2.1, ink);
            p->drawLine(QPointF(-11.0, 6.0), QPointF(-23.0, 6.0));
            drawFilledArrow(p, QPointF(-25.5, 6.0), QPointF(-1.0, 0.0), 4.4, 2.1, ink);

            // 中位：四口封闭 T 止挡
            for (double sy : {-1.0, 1.0}) {
                const double edgeY = sy * (boxH * 0.5);
                const double innerY = sy * (boxH * 0.5 - 4.2);
                for (double sx : {-4.0, 4.0}) {
                    p->drawLine(QPointF(sx, edgeY), QPointF(sx, innerY));
                    p->drawLine(QPointF(sx - 2.3, innerY), QPointF(sx + 2.3, innerY));
                }
            }

            // 右位：交叉换向
            p->drawLine(QPointF(11.0, -6.5), QPointF(23.2, 5.2));
            drawFilledArrow(p, QPointF(25.2, 7.2), QPointF(1.0, 0.95), 4.4, 2.1, ink);
            p->drawLine(QPointF(11.0, 6.5), QPointF(23.2, -5.2));
            drawFilledArrow(p, QPointF(25.2, -7.2), QPointF(1.0, -0.95), 4.4, 2.1, ink);

            // 左端电磁铁/力矩马达与右端对中弹簧
            p->setPen(QPen(hydBlue, subW));
            p->setBrush(paper);
            p->drawRect(QRectF(-36.5, -5.0, 9.5, 10.0));
            p->drawLine(QPointF(-35.5, 4.2), QPointF(-28.0, -4.2));
            drawIsoSpring(p, QPointF(27.0, 0.0), QPointF(36.0, 0.0), 2.8, 4, subPen);

            if (subType == "ServoValve") {
                // ISO 比例/伺服阀连续移动上下双平行线
                p->setPen(QPen(hydBlue, subW * 1.15));
                p->drawLine(QPointF(-25.5, -15.4), QPointF(25.5, -15.4));
                p->drawLine(QPointF(-25.5, 15.4), QPointF(25.5, 15.4));
            }
        } else if (subType == "Accumulator") {
            // ISO 1219 气囊/隔膜式蓄能器：立式胶囊压力容器 + 气液分隔线 + 充气三角 + 下接油管
            p->drawLine(QPointF(0.0, 13.0), QPointF(0.0, 22.0));
            p->setBrush(paper);
            p->drawRoundedRect(QRectF(-11.5, -19.0, 23.0, 32.0), 11.5, 11.5);
            p->setPen(subPen);
            p->drawLine(QPointF(-11.2, -2.5), QPointF(11.2, -2.5));
            p->setPen(QPen(hydBlue, subW));
            QPolygonF gasTri;
            gasTri << QPointF(-5.2, -11.5) << QPointF(5.2, -11.5) << QPointF(0.0, -4.8);
            p->drawPolygon(gasTri);
        } else if (subType == "Filter") {
            // ISO 1219 过滤器：旋转菱形壳体 + 纵向虚线滤网
            p->drawLine(QPointF(-40.0, 0.0), QPointF(-15.5, 0.0));
            p->drawLine(QPointF(15.5, 0.0), QPointF(40.0, 0.0));
            QPolygonF diamond;
            diamond << QPointF(-15.5, 0.0) << QPointF(0.0, -15.5) << QPointF(15.5, 0.0) << QPointF(0.0, 15.5);
            p->setBrush(paper);
            p->drawPolygon(diamond);
            QPen meshPen(hydBlue, subW, Qt::DashLine);
            meshPen.setDashPattern({2.6, 2.2});
            p->setPen(meshPen);
            p->drawLine(QPointF(0.0, -14.0), QPointF(0.0, 14.0));
        } else if (subType == "Pipe") {
            // 液压管路：带两端法兰凸缘的双壁管段 + 中心流道点划线
            p->drawLine(QPointF(-40.0, 0.0), QPointF(-22.0, 0.0));
            p->drawLine(QPointF(22.0, 0.0), QPointF(40.0, 0.0));
            p->setBrush(paper);
            p->drawRect(QRectF(-22.0, -5.0, 44.0, 10.0));
            p->drawLine(QPointF(-22.0, -8.5), QPointF(-22.0, 8.5));
            p->drawLine(QPointF(22.0, -8.5), QPointF(22.0, 8.5));
            p->setPen(pilotBluePen);
            p->drawLine(QPointF(-18.0, 0.0), QPointF(18.0, 0.0));
        } else {
            // 端口连接：快换插头/插座耦合器符号
            p->drawLine(QPointF(-40.0, 0.0), QPointF(-4.5, 0.0));
            p->drawLine(QPointF(4.5, 0.0), QPointF(40.0, 0.0));
            QPainterPath socket;
            socket.moveTo(-10.5, -7.5);
            socket.lineTo(-3.5, 0.0);
            socket.lineTo(-10.5, 7.5);
            p->drawPath(socket);
            p->setPen(QPen(hydBlue, mainW));
            p->drawLine(QPointF(4.5, -7.0), QPointF(4.5, 7.0));
            drawFilledArrow(p, QPointF(2.5, 0.0), QPointF(-1.0, 0.0), 5.5, 3.0, hydBlue);
            p->setPen(pilotBluePen);
            p->setBrush(Qt::NoBrush);
            p->drawEllipse(QPointF(0.0, 0.0), 12.5, 12.5);
        }
    } else if (col == "hydraulicCylinders") {
        // ISO 1219 双作用单杆液压缸：缸筒 + 活塞 + 右伸活塞杆 + A(无杆腔)/B(有杆腔)引线
        p->setPen(subPen);
        p->drawLine(QPointF(-40.0, -12.0), QPointF(-21.0, -12.0));
        p->drawLine(QPointF(-21.0, -12.0), QPointF(-21.0, -9.5));
        QPainterPath portB;
        portB.moveTo(-40.0, 12.0);
        portB.lineTo(11.0, 12.0);
        portB.lineTo(11.0, 9.5);
        p->drawPath(portB);

        p->setPen(mainPen);
        p->setBrush(paper);
        p->drawRect(QRectF(-26.0, -9.5, 43.0, 19.0));
        p->fillRect(QRectF(-8.0, -9.0, 4.8, 18.0), hydBlue);
        p->drawRect(QRectF(-3.2, -2.4, 34.0, 4.8));
        p->drawEllipse(QPointF(33.8, 0.0), 3.0, 3.0);
    } else if (col == "hydraulicMotors") {
        // ISO 1219 双向定量液压马达：圆 + 上下向内实心三角 + 右侧输出轴双线
        p->setPen(subPen);
        p->drawLine(QPointF(-40.0, -12.0), QPointF(-9.8, -12.0));
        p->drawLine(QPointF(-40.0, 12.0), QPointF(-9.8, 12.0));
        p->drawLine(QPointF(15.2, -2.8), QPointF(31.0, -2.8));
        p->drawLine(QPointF(15.2, 2.8), QPointF(31.0, 2.8));

        p->setPen(mainPen);
        p->setBrush(paper);
        p->drawEllipse(QPointF(0.0, 0.0), 15.5, 15.5);
        drawFilledArrow(p, QPointF(0.0, -6.5), QPointF(0.0, 1.0), 8.2, 4.6, hydBlue);
        drawFilledArrow(p, QPointF(0.0, 6.5), QPointF(0.0, -1.0), 8.2, 4.6, hydBlue);
    } else if (col == "powerSupplies") {
        // IEC 60617 直流母线电源：圆源 + 标准直流（实线/虚线）标识 + 极性标记
        p->drawLine(QPointF(14.5, 0.0), QPointF(40.0, 0.0));
        p->setBrush(paper);
        p->drawEllipse(QPointF(-1.0, 0.0), 15.5, 15.5);
        p->setPen(QPen(elecTeal, mainW * 1.05));
        p->drawLine(QPointF(-9.5, -3.2), QPointF(7.5, -3.2));
        p->drawLine(QPointF(-9.5, 3.2), QPointF(-5.2, 3.2));
        p->drawLine(QPointF(-3.0, 3.2), QPointF(1.2, 3.2));
        p->drawLine(QPointF(3.4, 3.2), QPointF(7.5, 3.2));
        p->setPen(subPen);
        p->drawLine(QPointF(21.0, -6.5), QPointF(27.0, -6.5));
        p->drawLine(QPointF(24.0, -9.5), QPointF(24.0, -3.5));
    } else if (col == "inverters") {
        // IEC 60617 DC/AC 伺服逆变器：方框对角分割 + 左上直流符号 + 右下交流正弦波
        p->drawLine(QPointF(-40.0, 0.0), QPointF(-14.5, 0.0));
        p->drawLine(QPointF(14.5, 0.0), QPointF(40.0, 0.0));
        p->setBrush(paper);
        p->drawRect(QRectF(-14.5, -14.5, 29.0, 29.0));
        p->setPen(subPen);
        p->drawLine(QPointF(-14.5, 14.5), QPointF(14.5, -14.5));
        p->setPen(QPen(elecTeal, mainW));
        p->drawLine(QPointF(-11.0, -8.2), QPointF(-2.0, -8.2));
        p->drawLine(QPointF(-11.0, -4.4), QPointF(-7.5, -4.4));
        p->drawLine(QPointF(-5.5, -4.4), QPointF(-2.0, -4.4));
        QPainterPath sine;
        sine.moveTo(0.5, 7.2);
        sine.cubicTo(3.2, 1.8, 5.2, 1.8, 6.5, 7.2);
        sine.cubicTo(7.8, 12.6, 9.8, 12.6, 12.2, 7.2);
        p->drawPath(sine);
    } else if (col == "electricMotors") {
        // IEC 60617 三相永磁同步/伺服电机：三相斜杠引线 + M/~ 圆 + 输出轴
        p->drawLine(QPointF(-40.0, 0.0), QPointF(-15.5, 0.0));
        p->setPen(subPen);
        for (double sx : {-30.0, -26.5, -23.0})
            p->drawLine(QPointF(sx - 1.6, 3.6), QPointF(sx + 1.6, -3.6));
        p->drawLine(QPointF(15.5, -2.5), QPointF(30.0, -2.5));
        p->drawLine(QPointF(15.5, 2.5), QPointF(30.0, 2.5));

        p->setPen(mainPen);
        p->setBrush(paper);
        p->drawEllipse(QPointF(0.0, 0.0), 15.5, 15.5);

        QPainterPath mGlyph;
        mGlyph.moveTo(-5.8, 2.5);
        mGlyph.lineTo(-5.8, -7.8);
        mGlyph.lineTo(0.0, -1.2);
        mGlyph.lineTo(5.8, -7.8);
        mGlyph.lineTo(5.8, 2.5);
        p->setPen(QPen(elecTeal, mainW * 1.08, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p->setBrush(Qt::NoBrush);
        p->drawPath(mGlyph);

        QPainterPath sine;
        sine.moveTo(-4.8, 8.2);
        sine.cubicTo(-2.4, 4.2, -0.8, 4.2, 0.0, 8.2);
        sine.cubicTo(0.8, 12.2, 2.4, 12.2, 4.8, 8.2);
        p->setPen(QPen(elecTeal, subW));
        p->drawPath(sine);
    } else if (col == "ehaActuators") {
        // 电液集成作动器 EHA：电机 M + 耦合微泵 + 集成作动筒
        p->drawLine(QPointF(-40.0, 0.0), QPointF(-30.0, 0.0));
        p->setPen(QPen(elecTeal, mainW));
        p->setBrush(paper);
        p->drawEllipse(QPointF(-21.0, 0.0), 9.0, 9.0);
        QPainterPath mMini;
        mMini.moveTo(-24.5, 3.0);
        mMini.lineTo(-24.5, -3.5);
        mMini.lineTo(-21.0, 0.6);
        mMini.lineTo(-17.5, -3.5);
        mMini.lineTo(-17.5, 3.0);
        p->setBrush(Qt::NoBrush);
        p->drawPath(mMini);

        p->setPen(subPen);
        p->drawLine(QPointF(-12.0, 0.0), QPointF(-7.5, 0.0));
        p->setPen(mainPen);
        p->setBrush(paper);
        p->drawEllipse(QPointF(-1.0, 0.0), 6.5, 6.5);
        drawFilledArrow(p, QPointF(4.8, 0.0), QPointF(1.0, 0.0), 4.6, 2.5, hydRed);
        p->drawLine(QPointF(5.5, 0.0), QPointF(9.5, 0.0));
        p->drawRect(QRectF(9.5, -7.5, 17.5, 15.0));
        p->fillRect(QRectF(16.0, -7.0, 3.5, 14.0), hydBlue);
        p->drawRect(QRectF(19.5, -1.8, 14.5, 3.6));
    } else if (col == "emaActuators") {
        // 机电集成作动器 EMA：电机 M + 滚珠丝杠斜纹传动套筒 + 推杆
        p->drawLine(QPointF(-40.0, 0.0), QPointF(-29.0, 0.0));
        p->setPen(QPen(elecTeal, mainW));
        p->setBrush(paper);
        p->drawEllipse(QPointF(-19.5, 0.0), 9.5, 9.5);
        QPainterPath mMini;
        mMini.moveTo(-23.2, 3.2);
        mMini.lineTo(-23.2, -3.6);
        mMini.lineTo(-19.5, 0.6);
        mMini.lineTo(-15.8, -3.6);
        mMini.lineTo(-15.8, 3.2);
        p->setBrush(Qt::NoBrush);
        p->drawPath(mMini);

        p->setPen(mainPen);
        p->drawLine(QPointF(-10.0, 0.0), QPointF(-5.5, 0.0));
        p->setBrush(paper);
        p->drawRect(QRectF(-5.5, -7.5, 23.5, 15.0));
        p->setPen(subPen);
        for (double sx : {-1.5, 3.5, 8.5, 13.5})
            p->drawLine(QPointF(sx - 2.0, 6.0), QPointF(sx + 2.0, -6.0));
        p->setPen(mainPen);
        p->drawRect(QRectF(18.0, -2.0, 15.0, 4.0));
        p->drawEllipse(QPointF(35.2, 0.0), 2.4, 2.4);
    }

    p->restore();
}

enum class ToolbarGlyph {
    WireMode,
    CircuitCheck,
    AutoLayout,
    FitView,
    ZoomIn,
    ZoomOut,
    ResetZoom,
    ExportPng
};

QIcon makeToolbarVectorIcon(ToolbarGlyph glyph, const QColor& strokeColor)
{
    QPixmap pm(30, 30);
    pm.setDevicePixelRatio(2.0);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing, true);
    const QPen pen(strokeColor, 1.35, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
    p.setPen(pen);
    p.setBrush(Qt::NoBrush);

    const auto drawPoly = [&](std::initializer_list<QPointF> pts) {
        QPolygonF poly;
        for (const QPointF& pt : pts) poly << pt;
        p.drawPolyline(poly);
    };

    switch (glyph) {
    case ToolbarGlyph::WireMode:
        p.drawEllipse(QPointF(3.5, 10.5), 2.0, 2.0);
        p.drawEllipse(QPointF(11.5, 4.5), 2.0, 2.0);
        drawPoly({QPointF(5.5, 10.5), QPointF(8.0, 10.5), QPointF(8.0, 4.5), QPointF(9.5, 4.5)});
        break;
    case ToolbarGlyph::CircuitCheck:
        p.drawRoundedRect(QRectF(2.2, 2.2, 10.6, 10.6), 2.5, 2.5);
        drawPoly({QPointF(4.8, 7.6), QPointF(6.8, 9.7), QPointF(10.5, 5.4)});
        break;
    case ToolbarGlyph::AutoLayout:
        p.drawRect(QRectF(2.0, 2.5, 4.2, 3.8));
        p.drawRect(QRectF(8.8, 2.5, 4.2, 3.8));
        p.drawRect(QRectF(8.8, 8.7, 4.2, 3.8));
        p.drawLine(QPointF(6.2, 4.4), QPointF(8.8, 4.4));
        drawPoly({QPointF(4.1, 6.3), QPointF(4.1, 10.6), QPointF(8.8, 10.6)});
        break;
    case ToolbarGlyph::FitView:
        drawPoly({QPointF(2.5, 5.5), QPointF(2.5, 2.5), QPointF(5.5, 2.5)});
        drawPoly({QPointF(9.5, 2.5), QPointF(12.5, 2.5), QPointF(12.5, 5.5)});
        drawPoly({QPointF(2.5, 9.5), QPointF(2.5, 12.5), QPointF(5.5, 12.5)});
        drawPoly({QPointF(9.5, 12.5), QPointF(12.5, 12.5), QPointF(12.5, 9.5)});
        break;
    case ToolbarGlyph::ZoomIn:
        p.drawEllipse(QPointF(6.6, 6.6), 4.3, 4.3);
        p.drawLine(QPointF(9.8, 9.8), QPointF(12.8, 12.8));
        p.drawLine(QPointF(4.6, 6.6), QPointF(8.6, 6.6));
        p.drawLine(QPointF(6.6, 4.6), QPointF(6.6, 8.6));
        break;
    case ToolbarGlyph::ZoomOut:
        p.drawEllipse(QPointF(6.6, 6.6), 4.3, 4.3);
        p.drawLine(QPointF(9.8, 9.8), QPointF(12.8, 12.8));
        p.drawLine(QPointF(4.6, 6.6), QPointF(8.6, 6.6));
        break;
    case ToolbarGlyph::ResetZoom:
        p.drawRoundedRect(QRectF(2.0, 3.0, 11.0, 9.0), 1.8, 1.8);
        p.drawLine(QPointF(5.2, 5.6), QPointF(5.2, 9.4));
        p.drawEllipse(QPointF(7.5, 6.5), 0.45, 0.45);
        p.drawEllipse(QPointF(7.5, 8.6), 0.45, 0.45);
        p.drawLine(QPointF(9.8, 5.6), QPointF(9.8, 9.4));
        break;
    case ToolbarGlyph::ExportPng:
        drawPoly({QPointF(3.0, 9.6), QPointF(3.0, 12.2), QPointF(12.0, 12.2), QPointF(12.0, 9.6)});
        p.drawLine(QPointF(7.5, 2.6), QPointF(7.5, 9.2));
        drawPoly({QPointF(5.0, 6.8), QPointF(7.5, 9.4), QPointF(10.0, 6.8)});
        break;
    }
    return QIcon(pm);
}

class SchematicView final : public QGraphicsView {
public:
    std::function<void(const QPointF& scenePos)> onSceneMouseMove;
    std::function<bool()> onRightClickCancel;
    std::function<QPointF(const QString& col, const QString& subType, const QPointF& rawScenePos)> onPreviewDropSpot;
    std::function<void(const QString& col, const QString& subType, const QPointF& rawScenePos)> onItemDropped;

    explicit SchematicView(QGraphicsScene* scene, QWidget* parent = nullptr) : QGraphicsView(scene, parent) {
        setRenderHints(QPainter::Antialiasing | QPainter::TextAntialiasing | QPainter::SmoothPixmapTransform);
        setViewportUpdateMode(QGraphicsView::FullViewportUpdate);
        setDragMode(QGraphicsView::ScrollHandDrag);
        setTransformationAnchor(QGraphicsView::AnchorUnderMouse);
        setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        setMouseTracking(true);
        viewport()->setMouseTracking(true);
        setAcceptDrops(true);
        viewport()->setAcceptDrops(true);
        const bool dark = MxFunctions::UiPalette::theme() == MxFunctions::UiPalette::Theme::Dark;
        setBackgroundBrush(dark ? MxFunctions::UiPalette::workspace() : QColor(250, 251, 253));
    }
protected:
    void mouseMoveEvent(QMouseEvent* event) override {
        if (onSceneMouseMove) onSceneMouseMove(mapToScene(event->pos()));
        QGraphicsView::mouseMoveEvent(event);
    }
    void mousePressEvent(QMouseEvent* event) override {
        if (event->button() == Qt::RightButton && onRightClickCancel && onRightClickCancel()) {
            event->accept();
            return;
        }
        QGraphicsView::mousePressEvent(event);
    }
    void wheelEvent(QWheelEvent* event) override {
        const double factor = event->angleDelta().y() > 0 ? 1.14 : (1.0 / 1.14);
        const double curScale = transform().m11();
        if ((factor > 1.0 && curScale < 3.5) || (factor < 1.0 && curScale > 0.25)) {
            scale(factor, factor);
        }
        event->accept();
    }
    void dragEnterEvent(QDragEnterEvent* event) override {
        if (event->mimeData() && event->mimeData()->hasFormat(QLatin1String(kSchematicMimeType))) {
            updateDropPreview(event->mimeData(), event->pos());
            event->acceptProposedAction();
            return;
        }
        QGraphicsView::dragEnterEvent(event);
    }
    void dragMoveEvent(QDragMoveEvent* event) override {
        if (event->mimeData() && event->mimeData()->hasFormat(QLatin1String(kSchematicMimeType))) {
            updateDropPreview(event->mimeData(), event->pos());
            event->acceptProposedAction();
            return;
        }
        QGraphicsView::dragMoveEvent(event);
    }
    void dragLeaveEvent(QDragLeaveEvent* event) override {
        if (m_dropPreviewActive) {
            m_dropPreviewActive = false;
            viewport()->update();
        }
        QGraphicsView::dragLeaveEvent(event);
    }
    void dropEvent(QDropEvent* event) override {
        if (event->mimeData() && event->mimeData()->hasFormat(QLatin1String(kSchematicMimeType))) {
            const QJsonObject payload = QJsonDocument::fromJson(
                event->mimeData()->data(QLatin1String(kSchematicMimeType))).object();
            const QString col = payload.value("col").toString();
            const QString subType = payload.value("subType").toString();
            m_dropPreviewActive = false;
            viewport()->update();
            if (!col.isEmpty() && onItemDropped) {
                onItemDropped(col, subType, mapToScene(event->pos()));
                event->acceptProposedAction();
                return;
            }
        }
        QGraphicsView::dropEvent(event);
    }
    void drawBackground(QPainter* painter, const QRectF& rect) override {
        QGraphicsView::drawBackground(painter, rect);
        painter->save();
        const bool dark = MxFunctions::UiPalette::theme() == MxFunctions::UiPalette::Theme::Dark;
        const QPen minorPen(dark ? MxFunctions::UiPalette::border().darker(135) : QColor(238, 242, 246), 1.0);
        const QPen majorPen(dark ? MxFunctions::UiPalette::border().darker(115) : QColor(225, 231, 239), 1.0);
        const double step = 24.0;
        const int ix0 = int(std::floor(rect.left() / step));
        const int ix1 = int(std::ceil(rect.right() / step));
        const int iy0 = int(std::floor(rect.top() / step));
        const int iy1 = int(std::ceil(rect.bottom() / step));

        painter->setPen(minorPen);
        for (int ix = ix0; ix <= ix1; ++ix) {
            if (ix % 4 == 0) continue;
            const double x = ix * step;
            painter->drawLine(QPointF(x, rect.top()), QPointF(x, rect.bottom()));
        }
        for (int iy = iy0; iy <= iy1; ++iy) {
            if (iy % 4 == 0) continue;
            const double y = iy * step;
            painter->drawLine(QPointF(rect.left(), y), QPointF(rect.right(), y));
        }

        painter->setPen(majorPen);
        for (int ix = ix0; ix <= ix1; ++ix) {
            if (ix % 4 != 0) continue;
            const double x = ix * step;
            painter->drawLine(QPointF(x, rect.top()), QPointF(x, rect.bottom()));
        }
        for (int iy = iy0; iy <= iy1; ++iy) {
            if (iy % 4 != 0) continue;
            const double y = iy * step;
            painter->drawLine(QPointF(rect.left(), y), QPointF(rect.right(), y));
        }
        painter->restore();
    }
    void drawForeground(QPainter* painter, const QRectF& rect) override {
        QGraphicsView::drawForeground(painter, rect);
        if (!m_dropPreviewActive) return;
        painter->save();
        painter->setRenderHints(QPainter::Antialiasing | QPainter::TextAntialiasing, true);
        const bool dark = MxFunctions::UiPalette::theme() == MxFunctions::UiPalette::Theme::Dark;
        const bool isNode = (m_dropCol == "hydraulicNodes");
        const QRectF box = (isNode ? QRectF(-72, -25, 144, 50) : QRectF(-96, -38, 192, 76)).translated(m_dropScenePos);
        QPen dashPen(MxFunctions::UiPalette::primary(), 1.5, Qt::DashLine);
        dashPen.setDashPattern({4.0, 3.0});
        painter->setPen(dashPen);
        painter->setBrush(dark ? QColor(30, 58, 95, 130) : QColor(239, 246, 255, 205));
        painter->drawRoundedRect(box, 4.0, 4.0);

        const bool isAcc = (m_dropCol == "hydraulicComponents" && m_dropSubType == "Accumulator");
        const QRectF symRect = isNode ? QRectF(-34, -22, 68, 24).translated(m_dropScenePos)
                             : isAcc  ? QRectF(-24, -17, 48, 44).translated(m_dropScenePos)
                                      : QRectF(-40, -30, 80, 44).translated(m_dropScenePos);
        drawEngineeringSchematicSymbol(painter, symRect, m_dropCol, m_dropSubType, dark);

        painter->setFont(makeSchematicFont(MxFunctions::UiMetrics::helperFontSize(), false));
        painter->setPen(MxFunctions::UiPalette::primary());
        const QRectF lblRect = isNode ? QRectF(-66, 4, 132, 18).translated(m_dropScenePos)
                             : isAcc  ? QRectF(-86, -34, 172, 16).translated(m_dropScenePos)
                                      : QRectF(-88, 16, 176, 18).translated(m_dropScenePos);
        painter->drawText(lblRect, Qt::AlignCenter, m_dropLabel);
        painter->restore();
    }

private:
    void updateDropPreview(const QMimeData* mime, const QPoint& viewPos) {
        const QJsonObject payload = QJsonDocument::fromJson(
            mime->data(QLatin1String(kSchematicMimeType))).object();
        m_dropCol = payload.value("col").toString();
        m_dropSubType = payload.value("subType").toString();
        m_dropLabel = payload.value("label").toString();
        const QPointF rawScene = mapToScene(viewPos);
        m_dropScenePos = onPreviewDropSpot
            ? onPreviewDropSpot(m_dropCol, m_dropSubType, rawScene)
            : QPointF(std::round(rawScene.x() / 24.0) * 24.0, std::round(rawScene.y() / 24.0) * 24.0);
        m_dropPreviewActive = !m_dropCol.isEmpty();
        viewport()->update();
    }

    bool m_dropPreviewActive = false;
    QString m_dropCol;
    QString m_dropSubType;
    QString m_dropLabel;
    QPointF m_dropScenePos;
};

class SchematicBlockItem final : public QGraphicsObject {
public:
    BlockKey key;
    QJsonObject row;
    QString title;
    QString subtitle;
    QString extraHint;
    QString telemetry;
    int severity = 0; // 0 none, 1 warning, 2 error
    bool treeHighlighted = false;
    bool groupHighlighted = false;
    bool dimmed = false;
    bool nodePickCandidate = false;
    QColor accentColor{34, 118, 178};
    QVector<PinSpec> pins;
    QString activePinKey;
    QString hoveredPinKey;
    QSet<QString> candidatePinKeys;

    std::function<void(const BlockKey&, const QPointF&)> onMovedCommit;
    std::function<void(const BlockKey&)> onClicked;
    std::function<void(const BlockKey&)> onDoubleClicked;
    std::function<bool(const BlockKey&, const QString& pinKey)> onPinClicked;

    SchematicBlockItem(BlockKey k, const QJsonObject& r, const NativeMotionDocument& doc)
        : key(std::move(k)), row(r) {
        setFlags(ItemIsMovable | ItemIsSelectable | ItemSendsGeometryChanges);
        setAcceptHoverEvents(true);
        configurePinsAndAppearance(doc);
    }

    QRectF boundingRect() const override {
        return QRectF(-118, -58, 236, 126);
    }

    QRectF cardBodyRect() const {
        if (key.collection == "hydraulicNodes") {
            const QString nt = row.value("nodeType").toString("Chamber");
            return (nt == "Tank" || nt == "PressureSource") ? QRectF(-74, -26, 148, 52) : QRectF(-72, -25, 144, 50);
        }
        return QRectF(-96, -38, 192, 76);
    }

    QPointF scenePinPos(const QString& pinKey) const {
        for (const auto& p : pins) if (p.key == pinKey) return mapToScene(p.localPos);
        return scenePos();
    }

    QPointF pinOutwardDir(const QString& pinKey) const {
        for (const auto& p : pins) {
            if (p.key != pinKey) continue;
            if (p.localPos.x() < -20.0) return QPointF(-1.0, 0.0);
            if (p.localPos.x() > 20.0) return QPointF(1.0, 0.0);
            if (p.localPos.y() > 15.0) return QPointF(0.0, 1.0);
            if (p.localPos.y() < -15.0) return QPointF(0.0, -1.0);
        }
        return QPointF(1.0, 0.0);
    }

    // forcedSide: 0 自动按相对方位选择外缘, 1 底边, -1 顶边, -2 左边, 2 右边
    std::pair<QPointF, QPointF> sceneHydNodeEdgeAnchor(const QPointF& otherPos,
                                                       int forcedSide = 0,
                                                       double slotOffset = 0.0) const {
        const QRectF r = cardBodyRect();
        const QPointF c = scenePos();
        if (forcedSide == 1) {
            const double xOff = std::clamp(slotOffset, -r.width() * 0.34, r.width() * 0.34);
            return {c + QPointF(xOff, r.bottom()), QPointF(0.0, 1.0)};
        }
        if (forcedSide == -1) {
            const double xOff = std::clamp(slotOffset, -r.width() * 0.34, r.width() * 0.34);
            return {c + QPointF(xOff, r.top()), QPointF(0.0, -1.0)};
        }
        if (forcedSide == -2) {
            const double yOff = std::clamp(slotOffset, -r.height() * 0.30, r.height() * 0.30);
            return {c + QPointF(r.left(), yOff), QPointF(-1.0, 0.0)};
        }
        if (forcedSide == 2) {
            const double yOff = std::clamp(slotOffset, -r.height() * 0.30, r.height() * 0.30);
            return {c + QPointF(r.right(), yOff), QPointF(1.0, 0.0)};
        }
        const double dx = otherPos.x() - c.x();
        const double dy = otherPos.y() - c.y();
        if (std::abs(dy) > 64.0 && std::abs(dx) < 92.0) {
            const double xOff = std::clamp(slotOffset, -r.width() * 0.30, r.width() * 0.30);
            if (dy < 0.0) return {c + QPointF(xOff, r.top()), QPointF(0.0, -1.0)};
            return {c + QPointF(xOff, r.bottom()), QPointF(0.0, 1.0)};
        }
        const double yOff = std::clamp(slotOffset, -r.height() * 0.28, r.height() * 0.28);
        if (dx < 0.0) return {c + QPointF(r.left(), yOff), QPointF(-1.0, 0.0)};
        return {c + QPointF(r.right(), yOff), QPointF(1.0, 0.0)};
    }

    void configurePinsAndAppearance(const NativeMotionDocument& doc) {
        title = row.value("name").toString();
        subtitle = blockTypeTitle(key.collection, row);
        extraHint.clear();
        pins.clear();
        setToolTip(title.isEmpty() ? subtitle : QStringLiteral("%1（%2）").arg(title, subtitle));

        if (key.collection == "hydraulicNodes") {
            const QString nt = row.value("nodeType").toString("Chamber");
            accentColor = nt == "Tank" ? QColor(37, 99, 168) : nt == "PressureSource" ? QColor(185, 28, 28) : QColor(3, 105, 161);
            PinSpec p{"node", nt == "Tank" ? QStringLiteral("T") : QStringLiteral("P"), QPointF(0, 0), true};
            pins.push_back(p);
        } else if (key.collection == "hydraulicComponents") {
            accentColor = QColor(3, 105, 161);
            const QString ct = row.value("componentType").toString();
            if (ct == "Pump") {
                pins.push_back({"suctionNodeId", QStringLiteral("吸"), QPointF(-96, -8)});
                pins.push_back({"deliveryNodeId", QStringLiteral("压"), QPointF(96, -8)});
            } else if (ct == "DirectionalValve" || ct == "ServoValve") {
                pins.push_back({"portPNodeId", QStringLiteral("P"), QPointF(-96, -20)});
                pins.push_back({"portTNodeId", QStringLiteral("T"), QPointF(-96, 4)});
                pins.push_back({"portANodeId", QStringLiteral("A"), QPointF(96, -20)});
                pins.push_back({"portBNodeId", QStringLiteral("B"), QPointF(96, 4)});
            } else if (ct == "Accumulator") {
                pins.push_back({"targetNodeId", QStringLiteral("口"), QPointF(0, 38)});
            } else if (ct == "PortConnection") {
                accentColor = QColor(180, 83, 9);
                const QString actPort = row.value("actuatorPort").toString("A") == "B"
                    ? QStringLiteral("油口B") : QStringLiteral("油口A");
                pins.push_back({"targetNodeId", QStringLiteral("节点"), QPointF(-96, -14)});
                PinSpec pAct{"actuatorEndpoint", actPort, QPointF(96, -14)};
                pAct.isPortConnActuatorEnd = true;
                pins.push_back(pAct);
                extraHint = formatPortConnDetail(doc, row);
            } else {
                pins.push_back({"inletNodeId", QStringLiteral("入"), QPointF(-96, -8)});
                pins.push_back({"outletNodeId", QStringLiteral("出"), QPointF(96, -8)});
            }
        } else if (key.collection == "hydraulicCylinders" || key.collection == "hydraulicMotors") {
            accentColor = QColor(3, 105, 161);
            pins.push_back({"portANodeId", QStringLiteral("A"), QPointF(-96, -20)});
            pins.push_back({"portBNodeId", QStringLiteral("B"), QPointF(-96, 4)});
        } else if (key.collection == "powerSupplies") {
            accentColor = QColor(15, 118, 110);
            PinSpec p{"dcOut", QStringLiteral("DC+"), QPointF(96, -8)};
            p.isSupplyOut = true;
            pins.push_back(p);
        } else if (key.collection == "inverters") {
            accentColor = QColor(15, 118, 110);
            PinSpec pIn{"supplyId", QStringLiteral("DC"), QPointF(-96, -8)};
            pIn.isInverterDcIn = true;
            PinSpec pOut{"acOut", QStringLiteral("UVW"), QPointF(96, -8)};
            pOut.isInverterAcOut = true;
            pins.push_back(pIn);
            pins.push_back(pOut);
        } else if (key.collection == "electricMotors" || key.collection == "ehaActuators" || key.collection == "emaActuators") {
            accentColor = QColor(15, 118, 110);
            PinSpec pIn{"inverterId", QStringLiteral("电"), QPointF(-96, -8)};
            pIn.isActuatorAcIn = true;
            pins.push_back(pIn);
        }
    }

    void paint(QPainter* painter, const QStyleOptionGraphicsItem*, QWidget*) override {
        painter->save();
        painter->setRenderHints(QPainter::Antialiasing | QPainter::TextAntialiasing, true);
        if (dimmed) painter->setOpacity(0.36);

        const bool dark = MxFunctions::UiPalette::theme() == MxFunctions::UiPalette::Theme::Dark;
        const int bodyPx = MxFunctions::UiMetrics::bodyFontSize();
        const int helperPx = MxFunctions::UiMetrics::helperFontSize();
        const bool isNode = (key.collection == "hydraulicNodes");
        const QString subType = extractSubType(key.collection, row);
        const bool isAcc = (key.collection == "hydraulicComponents" && subType == "Accumulator");
        const bool isPortConn = (key.collection == "hydraulicComponents" && subType == "PortConnection");
        const QRectF bodyRect = cardBodyRect();
        const bool selectedLook = isSelected() || treeHighlighted;

        // 工程制图图元底板（无彩色顶栏、无双层霓虹光晕）
        QColor fillCol = dark ? QColor(30, 41, 59) : QColor(255, 255, 255);
        if (isNode && subType == "Chamber" && !dark) fillCol = QColor(248, 250, 252);
        if (nodePickCandidate) {
            fillCol = dark ? QColor(6, 78, 59, 130) : QColor(236, 253, 245);
        } else if (selectedLook) {
            fillCol = dark ? QColor(30, 58, 95) : QColor(245, 249, 255);
        }

        QPen framePen(dark ? QColor(71, 85, 105) : QColor(186, 198, 213), 1.15);
        if (nodePickCandidate) {
            framePen = QPen(QColor(16, 185, 129), 1.8, Qt::DashLine);
        } else if (selectedLook) {
            framePen = QPen(MxFunctions::UiPalette::primary(), 1.8);
        } else if (groupHighlighted) {
            framePen = QPen(MxFunctions::UiPalette::primary(), 1.35);
        } else if (severity == 2) {
            framePen = QPen(QColor(220, 38, 38), 1.7);
        } else if (severity == 1) {
            framePen = QPen(QColor(217, 119, 6), 1.6);
        } else if (m_hoveredBody) {
            framePen = QPen(dark ? QColor(148, 163, 184) : QColor(132, 148, 168), 1.3);
        }

        painter->setPen(framePen);
        painter->setBrush(fillCol);
        painter->drawRoundedRect(bodyRect, 4.0, 4.0);

        // 选中态四角精密制图定位角标（替代 AI 发光描边）
        if (selectedLook && !nodePickCandidate) {
            painter->setPen(QPen(MxFunctions::UiPalette::primary(), 2.0, Qt::SolidLine, Qt::SquareCap));
            constexpr double tk = 5.0;
            painter->drawLine(QPointF(bodyRect.left(), bodyRect.top() + tk), QPointF(bodyRect.left(), bodyRect.top()));
            painter->drawLine(QPointF(bodyRect.left(), bodyRect.top()), QPointF(bodyRect.left() + tk, bodyRect.top()));
            painter->drawLine(QPointF(bodyRect.right() - tk, bodyRect.top()), QPointF(bodyRect.right(), bodyRect.top()));
            painter->drawLine(QPointF(bodyRect.right(), bodyRect.top()), QPointF(bodyRect.right(), bodyRect.top() + tk));
            painter->drawLine(QPointF(bodyRect.left(), bodyRect.bottom() - tk), QPointF(bodyRect.left(), bodyRect.bottom()));
            painter->drawLine(QPointF(bodyRect.left(), bodyRect.bottom()), QPointF(bodyRect.left() + tk, bodyRect.bottom()));
            painter->drawLine(QPointF(bodyRect.right() - tk, bodyRect.bottom()), QPointF(bodyRect.right(), bodyRect.bottom()));
            painter->drawLine(QPointF(bodyRect.right(), bodyRect.bottom()), QPointF(bodyRect.right(), bodyRect.bottom() - tk));
        }

        // 诊断告警右上角微标
        if (severity > 0) {
            const QColor sevCol = (severity == 2) ? QColor(220, 38, 38) : QColor(217, 119, 6);
            painter->setPen(Qt::NoPen);
            painter->setBrush(sevCol);
            painter->drawEllipse(QPointF(bodyRect.right() - 8.0, bodyRect.top() + 8.0), 3.6, 3.6);
        }

        // 1) 绘制端口至符号边界的内部工程引线
        const QColor leadCol = dark ? QColor(148, 163, 184) : QColor(71, 85, 105);
        painter->setPen(QPen(leadCol, 1.35, Qt::SolidLine, Qt::RoundCap));
        const QRectF symRect = isNode     ? QRectF(-34.0, -22.0, 68.0, 24.0)
                             : isAcc      ? QRectF(-24.0, -16.0, 48.0, 43.0)
                             : isPortConn ? QRectF(-34.0, -31.0, 68.0, 34.0)
                                          : QRectF(-40.0, -30.0, 80.0, 44.0);

        for (const auto& p : pins) {
            if (p.isHydNode) continue;
            if (p.localPos.x() < -20.0) {
                painter->drawLine(QPointF(p.localPos.x() + 4.5, p.localPos.y()),
                                  QPointF(symRect.left(), p.localPos.y()));
            } else if (p.localPos.x() > 20.0) {
                painter->drawLine(QPointF(symRect.right(), p.localPos.y()),
                                  QPointF(p.localPos.x() - 4.5, p.localPos.y()));
            } else if (p.localPos.y() > 20.0) {
                painter->drawLine(QPointF(p.localPos.x(), symRect.bottom()),
                                  QPointF(p.localPos.x(), p.localPos.y() - 4.5));
            }
        }

        // 2) 绘制核心 ISO 1219 / IEC 60617 矢量工程原理图符号
        drawEngineeringSchematicSymbol(painter, symRect, key.collection, subType, dark);

        // 3) 绘制单行去冗余元件标题（不再重复叠加类别顶栏）
        if (!isNode && !isAcc && !isPortConn) {
            painter->setPen(QPen(dark ? QColor(51, 65, 85) : QColor(241, 245, 249), 1.0));
            painter->drawLine(QPointF(bodyRect.left() + 8.0, 15.0), QPointF(bodyRect.right() - 8.0, 15.0));
        }

        const QString displayName = title.trimmed().isEmpty() ? subtitle : title.trimmed();
        painter->setFont(makeSchematicFont(isNode ? std::max(11, bodyPx - 1) : bodyPx, selectedLook));
        painter->setPen(nodePickCandidate
                            ? (dark ? QColor(110, 231, 183) : QColor(6, 95, 70))
                            : (dark ? QColor(241, 245, 249) : QColor(15, 23, 42)));
        const QFontMetrics fm = painter->fontMetrics();

        if (isNode) {
            const QRectF nameRect(bodyRect.left() + 6.0, 3.0, bodyRect.width() - 12.0, 19.0);
            const QString txt = nodePickCandidate
                ? QStringLiteral("%1 · 可选").arg(fm.elidedText(displayName, Qt::ElideRight, int(nameRect.width() - 34)))
                : fm.elidedText(displayName, Qt::ElideRight, int(nameRect.width()));
            painter->drawText(nameRect, Qt::AlignCenter, txt);
        } else if (isAcc) {
            const QRectF nameRect(bodyRect.left() + 8.0, -35.0, bodyRect.width() - 16.0, 17.0);
            painter->drawText(nameRect, Qt::AlignCenter,
                              fm.elidedText(displayName, Qt::ElideRight, int(nameRect.width())));
        } else if (isPortConn) {
            const QRectF nameRect(bodyRect.left() + 8.0, 3.0, bodyRect.width() - 16.0, 16.0);
            painter->drawText(nameRect, Qt::AlignCenter,
                              fm.elidedText(displayName, Qt::ElideRight, int(nameRect.width())));
            if (!extraHint.isEmpty()) {
                painter->setFont(makeSchematicFont(std::max(10, helperPx - 1), false));
                const bool incomplete = extraHint.contains(QStringLiteral("待选"));
                painter->setPen(incomplete ? QColor(180, 83, 9) : (dark ? QColor(148, 163, 184) : QColor(100, 116, 139)));
                const QRectF hintRect(bodyRect.left() + 6.0, 20.0, bodyRect.width() - 12.0, 15.0);
                painter->drawText(hintRect, Qt::AlignCenter,
                                  painter->fontMetrics().elidedText(extraHint, Qt::ElideMiddle, int(hintRect.width())));
            }
        } else {
            const QRectF nameRect(bodyRect.left() + 8.0, 16.0, bodyRect.width() - 16.0, 19.0);
            painter->drawText(nameRect, Qt::AlignCenter,
                              fm.elidedText(displayName, Qt::ElideRight, int(nameRect.width())));
        }

        // 4) 求解结果工程读数标牌（干净浅灰图纸标签，去除黑底绿字终端光效）
        if (!telemetry.isEmpty()) {
            painter->setFont(makeSchematicFont(std::max(10, helperPx - 1), false));
            const QRectF badge(-76.0, bodyRect.bottom() + 4.0, 152.0, 17.0);
            painter->setPen(QPen(dark ? QColor(71, 85, 105) : QColor(203, 213, 225), 1.0));
            painter->setBrush(dark ? QColor(30, 41, 59, 240) : QColor(241, 245, 249, 245));
            painter->drawRoundedRect(badge, 3.0, 3.0);
            painter->setPen(dark ? QColor(226, 232, 240) : QColor(15, 23, 42));
            painter->drawText(badge, Qt::AlignCenter, telemetry);
        }

        // 5) 绘制工程端子圆环与引线旁端口文字
        painter->setFont(makeSchematicFont(std::max(10, helperPx - 1), false));
        for (const auto& p : pins) {
            if (p.isHydNode) continue;
            const bool activePin = (p.key == activePinKey);
            const bool candidatePin = candidatePinKeys.contains(p.key);
            const bool hoveredPin = (p.key == hoveredPinKey);

            if (activePin || candidatePin || hoveredPin) {
                const QColor ringCol = activePin ? QColor(217, 119, 6)
                                     : candidatePin ? QColor(16, 185, 129)
                                                    : MxFunctions::UiPalette::primary();
                painter->setPen(QPen(ringCol, 1.4));
                painter->setBrush(QColor(ringCol.red(), ringCol.green(), ringCol.blue(), 36));
                painter->drawEllipse(p.localPos, 8.2, 8.2);
            }

            const qreal pinRadius = (activePin || candidatePin || hoveredPin) ? 5.0 : 4.2;
            const QColor strokeCol = activePin ? QColor(180, 83, 9)
                                   : candidatePin ? QColor(5, 150, 105)
                                   : hoveredPin ? MxFunctions::UiPalette::primary()
                                                : (dark ? QColor(203, 213, 225) : QColor(51, 65, 85));
            const QColor brushCol = activePin ? QColor(251, 191, 36)
                                  : candidatePin ? QColor(16, 185, 129)
                                  : hoveredPin ? (dark ? QColor(30, 64, 175) : QColor(219, 234, 254))
                                               : (dark ? QColor(15, 23, 42) : QColor(255, 255, 255));
            painter->setPen(QPen(strokeCol, 1.55));
            painter->setBrush(brushCol);
            painter->drawEllipse(p.localPos, pinRadius, pinRadius);

            QRectF lblRect;
            Qt::Alignment align = Qt::AlignCenter;
            if (p.localPos.x() < -20.0) {
                lblRect = QRectF(p.localPos.x() + 8.0, p.localPos.y() - 14.0, 44.0, 13.0);
                align = Qt::AlignLeft | Qt::AlignBottom;
            } else if (p.localPos.x() > 20.0) {
                lblRect = QRectF(p.localPos.x() - 52.0, p.localPos.y() - 14.0, 44.0, 13.0);
                align = Qt::AlignRight | Qt::AlignBottom;
            } else {
                lblRect = QRectF(p.localPos.x() + 6.0, p.localPos.y() - 18.0, 28.0, 13.0);
                align = Qt::AlignLeft | Qt::AlignVCenter;
            }
            painter->setPen(candidatePin ? QColor(5, 150, 105)
                                         : (dark ? QColor(148, 163, 184) : QColor(71, 85, 105)));
            painter->drawText(lblRect, align, p.label);
        }
        painter->restore();
    }

protected:
    void hoverEnterEvent(QGraphicsSceneHoverEvent* event) override {
        m_hoveredBody = true;
        update();
        QGraphicsObject::hoverEnterEvent(event);
    }

    void hoverMoveEvent(QGraphicsSceneHoverEvent* event) override {
        QString hitPin;
        for (const auto& p : pins) {
            if (p.isHydNode) continue;
            if (QLineF(event->pos(), p.localPos).length() <= 12.0) {
                hitPin = p.key;
                break;
            }
        }
        if (hitPin != hoveredPinKey) {
            hoveredPinKey = hitPin;
            setCursor(!hitPin.isEmpty() || nodePickCandidate ? Qt::PointingHandCursor : Qt::OpenHandCursor);
            update();
        }
        QGraphicsObject::hoverMoveEvent(event);
    }

    void hoverLeaveEvent(QGraphicsSceneHoverEvent* event) override {
        m_hoveredBody = false;
        if (!hoveredPinKey.isEmpty()) {
            hoveredPinKey.clear();
            unsetCursor();
        }
        update();
        QGraphicsObject::hoverLeaveEvent(event);
    }

    void mousePressEvent(QGraphicsSceneMouseEvent* event) override {
        if (event->button() == Qt::LeftButton && onPinClicked) {
            for (const auto& p : pins) {
                const double r = p.isHydNode ? 34.0 : 13.0;
                if (QLineF(event->pos(), p.localPos).length() <= r) {
                    if (onPinClicked(key, p.key)) {
                        event->accept();
                        return;
                    }
                }
            }
        }
        m_pressPos = pos();
        m_pressScenePos = event->scenePos();
        QGraphicsObject::mousePressEvent(event);
    }

    void mouseReleaseEvent(QGraphicsSceneMouseEvent* event) override {
        QGraphicsObject::mouseReleaseEvent(event);
        const bool moved = QLineF(m_pressPos, pos()).length() > 1.5;
        if (moved && onMovedCommit) {
            onMovedCommit(key, pos());
        } else if (!moved && event->button() == Qt::LeftButton
                   && QLineF(m_pressScenePos, event->scenePos()).length() <= 4.0 && onClicked) {
            onClicked(key);
        }
    }

    void mouseDoubleClickEvent(QGraphicsSceneMouseEvent* event) override {
        if (onDoubleClicked) onDoubleClicked(key);
        event->accept();
    }

private:
    QPointF m_pressPos;
    QPointF m_pressScenePos;
    bool m_hoveredBody = false;
};

// 左侧元件库图块按钮：同时支持单击置入画布与拖拽放置到指定网格坐标
class SchematicPaletteTile final : public QPushButton {
public:
    SchematicPaletteTile(QString label, QString col, QString subType, QWidget* parent = nullptr)
        : QPushButton(parent), m_label(std::move(label)), m_col(std::move(col)), m_subType(std::move(subType))
    {
        setProperty("mxBtnNoTheme", true);
        setText(m_label);
        setCursor(Qt::PointingHandCursor);
        setFixedHeight(54);
        setMinimumWidth(88);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        setToolTip(QStringLiteral("%1 — 单击置入画布中心，或按住拖拽至画布指定位置").arg(m_label));
    }

    const QString& labelText() const { return m_label; }
    const QString& collection() const { return m_col; }
    const QString& subType() const { return m_subType; }

protected:
    void enterEvent(QEvent* event) override {
        m_hovered = true;
        update();
        QPushButton::enterEvent(event);
    }
    void leaveEvent(QEvent* event) override {
        m_hovered = false;
        update();
        QPushButton::leaveEvent(event);
    }
    void mousePressEvent(QMouseEvent* event) override {
        if (event->button() == Qt::LeftButton) {
            m_pressPos = event->pos();
            m_dragStarted = false;
        }
        QPushButton::mousePressEvent(event);
    }
    void mouseMoveEvent(QMouseEvent* event) override {
        if ((event->buttons() & Qt::LeftButton) && !m_dragStarted) {
            if ((event->pos() - m_pressPos).manhattanLength() >= QApplication::startDragDistance()) {
                m_dragStarted = true;
                setDown(false);
                update();

                auto* mime = new QMimeData;
                const QJsonObject payload{
                    {"col", m_col},
                    {"subType", m_subType},
                    {"label", m_label}
                };
                mime->setData(QLatin1String(kSchematicMimeType),
                              QJsonDocument(payload).toJson(QJsonDocument::Compact));

                auto* drag = new QDrag(this);
                drag->setMimeData(mime);
                const QPixmap preview = buildDragPreviewPixmap();
                drag->setPixmap(preview);
                const qreal dpr = std::max(1.0, preview.devicePixelRatio());
                drag->setHotSpot(QPoint(int(preview.width() / (2.0 * dpr)), int(preview.height() / (2.0 * dpr))));
                drag->exec(Qt::CopyAction);
                return;
            }
        }
        QPushButton::mouseMoveEvent(event);
    }
    void mouseReleaseEvent(QMouseEvent* event) override {
        if (m_dragStarted) {
            m_dragStarted = false;
            setDown(false);
            update();
            event->accept();
            return;
        }
        QPushButton::mouseReleaseEvent(event);
    }
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHints(QPainter::Antialiasing | QPainter::TextAntialiasing, true);
        const bool dark = MxFunctions::UiPalette::theme() == MxFunctions::UiPalette::Theme::Dark;
        const QRectF r = QRectF(rect()).adjusted(0.6, 0.6, -0.6, -0.6);

        QColor bg = dark ? QColor(30, 41, 59) : QColor(255, 255, 255);
        QColor border = dark ? QColor(71, 85, 105) : QColor(203, 213, 225);
        if (isDown()) {
            bg = MxFunctions::UiPalette::selected();
            border = MxFunctions::UiPalette::primary();
        } else if (m_hovered) {
            bg = dark ? QColor(38, 52, 73) : QColor(248, 250, 252);
            border = MxFunctions::UiPalette::primary();
        }
        p.setPen(QPen(border, (m_hovered || isDown()) ? 1.25 : 1.0));
        p.setBrush(bg);
        p.drawRoundedRect(r, 4.0, 4.0);

        const QRectF symRect(8.0, 4.0, width() - 16.0, 30.0);
        drawEngineeringSchematicSymbol(&p, symRect, m_col, m_subType, dark);

        const int fontPx = std::max(11, MxFunctions::UiMetrics::helperFontSize());
        p.setFont(makeSchematicFont(fontPx, false));
        p.setPen(dark ? QColor(226, 232, 240) : QColor(30, 41, 59));
        const QRectF txtRect(3.0, 35.0, width() - 6.0, 16.0);
        p.drawText(txtRect, Qt::AlignCenter,
                   p.fontMetrics().elidedText(m_label, Qt::ElideRight, int(txtRect.width())));
    }

private:
    QPixmap buildDragPreviewPixmap() const {
        const qreal dpr = std::max(1.0, devicePixelRatioF());
        const QSize logicalSize(148, 58);
        QPixmap pm(QSize(int(logicalSize.width() * dpr), int(logicalSize.height() * dpr)));
        pm.setDevicePixelRatio(dpr);
        pm.fill(Qt::transparent);

        QPainter p(&pm);
        p.setRenderHints(QPainter::Antialiasing | QPainter::TextAntialiasing, true);
        const bool dark = MxFunctions::UiPalette::theme() == MxFunctions::UiPalette::Theme::Dark;
        const QRectF box(1.0, 1.0, logicalSize.width() - 2.0, logicalSize.height() - 2.0);
        p.setPen(QPen(MxFunctions::UiPalette::primary(), 1.5));
        p.setBrush(dark ? QColor(30, 41, 59, 238) : QColor(255, 255, 255, 242));
        p.drawRoundedRect(box, 4.0, 4.0);

        drawEngineeringSchematicSymbol(&p, QRectF(26.0, 4.0, 96.0, 33.0), m_col, m_subType, dark);
        p.setFont(makeSchematicFont(std::max(11, MxFunctions::UiMetrics::helperFontSize()), false));
        p.setPen(dark ? QColor(241, 245, 249) : QColor(15, 23, 42));
        p.drawText(QRectF(6.0, 38.0, logicalSize.width() - 12.0, 16.0), Qt::AlignCenter, m_label);
        return pm;
    }

    QString m_label;
    QString m_col;
    QString m_subType;
    QPoint m_pressPos;
    bool m_hovered = false;
    bool m_dragStarted = false;
};

struct WireRecord {
    QGraphicsPathItem* item = nullptr;
    QGraphicsPathItem* halo = nullptr;
    BlockKey endpointA;
    BlockKey endpointB;
};

} // namespace

struct MultiphysicsSchematicDialog::Impl {
    NativeMotionDocument doc;
    const RigidResult* solvedResult = nullptr;
    int frameIndex = 0;
    Callbacks callbacks;

    QGraphicsScene* scene = nullptr;
    SchematicView* view = nullptr;
    QPushButton* wireModeBtn = nullptr;
    QFrame* pickBanner = nullptr;
    QLabel* pickBannerLabel = nullptr;
    QPushButton* cancelPickBtn = nullptr;
    QLabel* statusLabel = nullptr;
    QSlider* frameSlider = nullptr;
    QLabel* frameTimeLabel = nullptr;
    bool initialFitDone = false;
    bool initialLayoutChecked = false;
    bool diagnosticsHighlighted = false;
    bool inPinMouseDispatch = false;
    bool deferredRebuildPending = false;
    std::set<BlockKey> verifiedEntitySet;

    std::map<BlockKey, SchematicBlockItem*> blockItems;
    std::vector<WireRecord> wireItems;
    QGraphicsPathItem* rubberBandItem = nullptr;
    QPointF lastMouseScenePos{0.0, 0.0};
    MotionDiagnosticReport lastReport;

    // 当前树/画布选中态
    QString selectedCollection;
    int selectedId = -1;

    // 端口直接连线态
    bool hasPendingPin = false;
    BlockKey pendingBlock;
    QString pendingPin;

    // 参数面板发起的可视化拾取态
    PickRequest activePick;

    void putEntity(const QString& col, const QJsonObject& updated) {
        auto data = doc.root.value("motionData").toObject();
        QJsonArray arr = data.value(col).toArray();
        const int id = updated.value("id").toInt(-1);
        bool found = false;
        for (int i = 0; i < arr.size(); ++i) {
            if (arr[i].toObject().value("id").toInt(-1) == id) {
                arr[i] = updated;
                found = true;
                break;
            }
        }
        if (!found) arr.append(updated);
        data.insert(col, arr);
        doc.root.insert("motionData", data);
    }

    int allocateId(const QString& col) const {
        int maxId = 0;
        for (const auto& v : doc.collection(col))
            maxId = std::max(maxId, v.toObject().value("id").toInt(0));
        return maxId + 1;
    }

    QString pinDisplayName(const BlockKey& bk, const QString& pinKey) const {
        if (blockItems.count(bk)) {
            for (const auto& p : blockItems.at(bk)->pins)
                if (p.key == pinKey) return p.label;
        }
        return pinKey;
    }

    bool isCompatibleWithPendingWire(const BlockKey& targetBlock, const QString& targetPin) const {
        if (!hasPendingPin) return false;
        if (targetBlock == pendingBlock && targetPin == pendingPin) return false;

        const auto isElecActuator = [](const QString& c) {
            return c == "electricMotors" || c == "ehaActuators" || c == "emaActuators";
        };
        const auto isHydActuator = [](const QString& c) {
            return c == "hydraulicCylinders" || c == "hydraulicMotors";
        };
        const auto isHydPortOwner = [&](const QString& c) {
            return c == "hydraulicComponents" || isHydActuator(c);
        };

        // 电源 <-> 逆变器
        if (pendingBlock.collection == "powerSupplies")
            return targetBlock.collection == "inverters" && targetPin == "supplyId";
        if (pendingBlock.collection == "inverters" && pendingPin == "supplyId")
            return targetBlock.collection == "powerSupplies";

        // 逆变器 <-> 电机 / EHA / EMA
        if (pendingBlock.collection == "inverters" && pendingPin == "acOut")
            return isElecActuator(targetBlock.collection) && targetPin == "inverterId";
        if (isElecActuator(pendingBlock.collection))
            return targetBlock.collection == "inverters" && targetPin == "acOut";

        // 端口连接右端 (actuatorEndpoint) <-> 液压缸 / 液压马达 A/B 口
        const bool firstIsPortConnAct = (pendingBlock.collection == "hydraulicComponents" && pendingPin == "actuatorEndpoint");
        const bool secondIsPortConnAct = (targetBlock.collection == "hydraulicComponents" && targetPin == "actuatorEndpoint");
        if (firstIsPortConnAct)
            return isHydActuator(targetBlock.collection) && (targetPin == "portANodeId" || targetPin == "portBNodeId");
        if (secondIsPortConnAct)
            return isHydActuator(pendingBlock.collection) && (pendingPin == "portANodeId" || pendingPin == "portBNodeId");

        // 液压节点 <-> 任意液压油口
        if (pendingBlock.collection == "hydraulicNodes")
            return isHydPortOwner(targetBlock.collection) && targetPin != "actuatorEndpoint";
        if (isHydPortOwner(pendingBlock.collection))
            return targetBlock.collection == "hydraulicNodes"
                   || (isHydPortOwner(targetBlock.collection) && targetBlock != pendingBlock && targetPin != "actuatorEndpoint");
        return false;
    }

    bool isCompatibleWithPickRequest(const BlockKey& targetBlock, const QString& targetPin) const {
        switch (activePick.target) {
        case PickTarget::HydraulicNode:
            return targetBlock.collection == "hydraulicNodes";
        case PickTarget::HydraulicActuatorPort:
            return (targetBlock.collection == "hydraulicCylinders" || targetBlock.collection == "hydraulicMotors")
                   && (targetPin == "portANodeId" || targetPin == "portBNodeId");
        case PickTarget::PowerSupply:
            return targetBlock.collection == "powerSupplies";
        case PickTarget::Inverter:
            return targetBlock.collection == "inverters";
        case PickTarget::None:
        default:
            return false;
        }
    }

    void updateBannerAndVisualStates() {
        const bool picking = (activePick.target != PickTarget::None);
        if (pickBanner) {
            if (picking) {
                QString targetDesc;
                switch (activePick.target) {
                case PickTarget::HydraulicNode:
                    targetDesc = QStringLiteral("请点击图中绿色高亮的油箱、压力源或液压容腔节点");
                    break;
                case PickTarget::HydraulicActuatorPort:
                    targetDesc = QStringLiteral("请点击液压缸或液压马达左侧绿色高亮的 A / B 油口端子");
                    break;
                case PickTarget::PowerSupply:
                    targetDesc = QStringLiteral("请点击图中绿色高亮的直流电源");
                    break;
                case PickTarget::Inverter:
                    targetDesc = QStringLiteral("请点击图中绿色高亮的伺服逆变器");
                    break;
                default:
                    break;
                }
                pickBannerLabel->setText(QStringLiteral("%1：%2（右键或 Esc 取消）")
                                             .arg(activePick.promptTitle, targetDesc));
                pickBanner->show();
            } else if (hasPendingPin) {
                const QString ownerName = doc.entity(pendingBlock.collection, pendingBlock.id).value("name").toString();
                pickBannerLabel->setText(
                    QStringLiteral("连线起点 %1.%2 — 请点击绿色高亮的目标端口或节点（右键或 Esc 取消）")
                        .arg(ownerName, pinDisplayName(pendingBlock, pendingPin)));
                pickBanner->show();
            } else {
                pickBanner->hide();
            }
        }

        const bool groupSel = !selectedCollection.isEmpty() && selectedId < 0;
        for (auto& [bk, item] : blockItems) {
            item->activePinKey.clear();
            item->candidatePinKeys.clear();
            item->nodePickCandidate = false;
            item->treeHighlighted = (!selectedCollection.isEmpty() && selectedId >= 0
                                     && bk.collection == selectedCollection && bk.id == selectedId);
            item->groupHighlighted = (groupSel && bk.collection == selectedCollection);
            item->dimmed = false;

            if (picking) {
                const bool isOwner = (bk.collection == activePick.ownerCollection && bk.id == activePick.ownerId);
                if (isOwner) {
                    item->treeHighlighted = true;
                    item->activePinKey = activePick.ownerPinKey;
                }
                bool anyMatch = false;
                if (activePick.target == PickTarget::HydraulicNode && bk.collection == "hydraulicNodes") {
                    item->nodePickCandidate = true;
                    anyMatch = true;
                } else if (activePick.target == PickTarget::PowerSupply && bk.collection == "powerSupplies") {
                    item->nodePickCandidate = true;
                    item->candidatePinKeys.insert("dcOut");
                    anyMatch = true;
                } else if (activePick.target == PickTarget::Inverter && bk.collection == "inverters") {
                    item->nodePickCandidate = true;
                    item->candidatePinKeys.insert("acOut");
                    anyMatch = true;
                } else {
                    for (const auto& p : item->pins) {
                        if (isCompatibleWithPickRequest(bk, p.key)) {
                            item->candidatePinKeys.insert(p.key);
                            anyMatch = true;
                        }
                    }
                }
                item->dimmed = (!anyMatch && !isOwner);
            } else if (hasPendingPin) {
                if (bk == pendingBlock) {
                    item->activePinKey = pendingPin;
                    item->treeHighlighted = true;
                } else {
                    bool anyMatch = false;
                    for (const auto& p : item->pins) {
                        if (isCompatibleWithPendingWire(bk, p.key)) {
                            if (p.isHydNode) item->nodePickCandidate = true;
                            else item->candidatePinKeys.insert(p.key);
                            anyMatch = true;
                        }
                    }
                    item->dimmed = !anyMatch;
                }
            } else if (groupSel) {
                item->dimmed = !item->groupHighlighted;
            }
            item->setSelected(item->treeHighlighted);
            item->update();
        }

        // 更新连接线高亮态
        for (const auto& w : wireItems) {
            const bool endpointSelected = (!selectedCollection.isEmpty() && selectedId >= 0)
                && ((w.endpointA.collection == selectedCollection && w.endpointA.id == selectedId)
                    || (w.endpointB.collection == selectedCollection && w.endpointB.id == selectedId));
            if (w.halo) w.halo->setVisible(endpointSelected);
        }

        updateRubberBand(lastMouseScenePos);
    }

    void updateRubberBand(const QPointF& cursorScenePos) {
        lastMouseScenePos = cursorScenePos;
        if (!scene) return;

        bool showBand = false;
        QPointF startPos;
        QColor bandColor(24, 144, 255);

        if (hasPendingPin && blockItems.count(pendingBlock)) {
            startPos = blockItems.at(pendingBlock)->scenePinPos(pendingPin);
            showBand = true;
            bandColor = QColor(16, 185, 129);
        } else if (activePick.target != PickTarget::None && !activePick.ownerCollection.isEmpty() && activePick.ownerId >= 0) {
            const BlockKey ownerKey{activePick.ownerCollection, activePick.ownerId};
            if (blockItems.count(ownerKey)) {
                startPos = activePick.ownerPinKey.isEmpty()
                    ? blockItems.at(ownerKey)->scenePos()
                    : blockItems.at(ownerKey)->scenePinPos(activePick.ownerPinKey);
                showBand = true;
                bandColor = QColor(24, 144, 255);
            }
        }

        if (!showBand) {
            if (rubberBandItem) rubberBandItem->setVisible(false);
            return;
        }

        // 靠近兼容端口时自动磁吸预览终点
        QPointF endPos = cursorScenePos;
        double bestDist = 22.0;
        for (const auto& [bk, item] : blockItems) {
            if (item->nodePickCandidate) {
                const double d = QLineF(cursorScenePos, item->scenePos()).length();
                if (d < 36.0 && d < bestDist + 14.0) {
                    endPos = item->scenePos();
                    bestDist = d;
                }
            }
            for (const auto& p : item->pins) {
                if (!item->candidatePinKeys.contains(p.key)) continue;
                const QPointF pinScene = item->scenePinPos(p.key);
                const double d = QLineF(cursorScenePos, pinScene).length();
                if (d < bestDist) {
                    bestDist = d;
                    endPos = pinScene;
                }
            }
        }

        if (!rubberBandItem) {
            rubberBandItem = scene->addPath(QPainterPath(), QPen(bandColor, 2.4, Qt::DashLine, Qt::RoundCap));
            rubberBandItem->setZValue(20.0);
        }
        rubberBandItem->setPen(QPen(bandColor, 2.4, Qt::DashLine, Qt::RoundCap));
        rubberBandItem->setPath(makeCubicWirePath(startPos, endPos));
        rubberBandItem->setVisible(true);
    }

    void commitAndRefresh(const QString& statusMsg = {}) {
        if (callbacks.commitDocument) {
            NativeMotionDocument copy = doc;
            callbacks.commitDocument(std::move(copy));
        }
        if (callbacks.runDiagnostics) {
            lastReport = callbacks.runDiagnostics(doc);
        }
        if (inPinMouseDispatch && scene) {
            if (!deferredRebuildPending) {
                deferredRebuildPending = true;
                QTimer::singleShot(0, scene, [this] {
                    if (!deferredRebuildPending) return;
                    deferredRebuildPending = false;
                    rebuildScene(false);
                    updateTelemetryLabels();
                });
            }
        } else {
            deferredRebuildPending = false;
            rebuildScene(false);
            updateTelemetryLabels();
        }
        if (!statusMsg.isEmpty() && statusLabel) statusLabel->setText(statusMsg);
    }

    static QRectF staticCardRect(const QString& col, const QJsonObject& row) {
        if (col == "hydraulicNodes") {
            const QString nt = row.value("nodeType").toString("Chamber");
            return (nt == "Tank" || nt == "PressureSource") ? QRectF(-74, -26, 148, 52) : QRectF(-72, -25, 144, 50);
        }
        return QRectF(-96, -38, 192, 76);
    }

    static QRectF staticPaddedBox(const QString& col, const QJsonObject& row, double cx, double cy,
                                  double padX = 12.0, double padY = 10.0) {
        return staticCardRect(col, row).translated(cx, cy).adjusted(-padX, -padY, padX, padY + 6.0);
    }

    std::set<BlockKey> currentEnabledEntitySet() const {
        std::set<BlockKey> res;
        const QStringList allCols{
            "hydraulicNodes", "hydraulicComponents", "hydraulicCylinders", "hydraulicMotors",
            "powerSupplies", "inverters", "electricMotors", "ehaActuators", "emaActuators"
        };
        for (const auto& col : allCols) {
            for (const auto& v : doc.collection(col)) {
                const auto o = v.toObject();
                if (!o.value("enabled").toBool(true)) continue;
                res.insert(BlockKey{col, o.value("id").toInt(-1)});
            }
        }
        return res;
    }

    QPointF findNonOverlappingSpot(const QString& col, const QJsonObject& row,
                                   const QPointF& preferred, const BlockKey& ignoreKey = {}) const {
        const QStringList allCols{
            "hydraulicNodes", "hydraulicComponents", "hydraulicCylinders", "hydraulicMotors",
            "powerSupplies", "inverters", "electricMotors", "ehaActuators", "emaActuators"
        };
        QVector<QRectF> occupied;
        for (const auto& c : allCols) {
            for (const auto& v : doc.collection(c)) {
                const auto o = v.toObject();
                if (!o.value("enabled").toBool(true)) continue;
                const BlockKey bk{c, o.value("id").toInt(-1)};
                if (bk == ignoreKey || !o.contains("schemX") || !o.contains("schemY")) continue;
                occupied.push_back(staticPaddedBox(c, o, o.value("schemX").toDouble(), o.value("schemY").toDouble(), 16.0, 14.0));
            }
        }
        const auto isFree = [&](double x, double y) {
            const QRectF cand = staticPaddedBox(col, row, x, y, 16.0, 14.0);
            for (const QRectF& occ : occupied) {
                if (cand.intersects(occ)) return false;
            }
            return true;
        };
        const double gx = std::round(preferred.x() / 24.0) * 24.0;
        const double gy = std::round(preferred.y() / 24.0) * 24.0;
        if (isFree(gx, gy)) return QPointF(gx, gy);
        for (int ring = 1; ring <= 18; ++ring) {
            for (int dy = -ring; dy <= ring; ++dy) {
                for (int dx = -ring; dx <= ring; ++dx) {
                    if (std::abs(dx) != ring && std::abs(dy) != ring) continue;
                    const double cx = gx + dx * 108.0;
                    const double cy = gy + dy * 96.0;
                    if (isFree(cx, cy)) return QPointF(cx, cy);
                }
            }
        }
        return QPointF(gx, gy + 220.0);
    }

    bool hasSchematicLayoutIssues() const {
        const QStringList allCols{
            "hydraulicNodes", "hydraulicComponents", "hydraulicCylinders", "hydraulicMotors",
            "powerSupplies", "inverters", "electricMotors", "ehaActuators", "emaActuators"
        };
        struct Entry { BlockKey key; QJsonObject row; QRectF box; double x = 0.0; double y = 0.0; };
        QVector<Entry> entries;
        std::map<BlockKey, QPointF> posMap;
        int totalEnabled = 0;
        for (const auto& col : allCols) {
            for (const auto& v : doc.collection(col)) {
                const auto o = v.toObject();
                if (!o.value("enabled").toBool(true)) continue;
                ++totalEnabled;
                if (!o.contains("schemX") || !o.contains("schemY")) continue;
                const double x = o.value("schemX").toDouble();
                const double y = o.value("schemY").toDouble();
                const BlockKey bk{col, o.value("id").toInt(-1)};
                posMap[bk] = QPointF(x, y);
                entries.push_back({bk, o, staticPaddedBox(col, o, x, y, 6.0, 6.0), x, y});
            }
        }
        // 当存在启用元件但尚无任何坐标（如首次打开外部导入的算例）时才触发全图自动排布；
        // 若已有手动拖放或已排布好的卡片，仅对新增缺失坐标的图元走增量空位分配，保留用户排布
        if (totalEnabled > 0 && entries.isEmpty()) return true;
        // 检测任意两个卡片是否发生重叠
        for (int i = 0; i < entries.size(); ++i) {
            for (int j = i + 1; j < entries.size(); ++j) {
                if (entries[i].box.intersects(entries[j].box)) return true;
            }
        }
        // 检测蓄能器是否错误排在母管下方（蓄能器油口位于底边，排在下方会导致连线纵向穿透自身卡片）
        for (const auto& e : entries) {
            if (e.key.collection != "hydraulicComponents") continue;
            const QString ct = e.row.value("componentType").toString();
            if (ct == "Accumulator") {
                const BlockKey nk{"hydraulicNodes", e.row.value("targetNodeId").toInt(-1)};
                if (posMap.count(nk) && e.y > posMap.at(nk).y() - 36.0) return true;
            }
        }
        return false;
    }

    void resolveRemainingOverlaps() {
        const QStringList allCols{
            "hydraulicNodes", "hydraulicComponents", "hydraulicCylinders", "hydraulicMotors",
            "powerSupplies", "inverters", "electricMotors", "ehaActuators", "emaActuators"
        };
        struct ItemPos { BlockKey key; QJsonObject row; double x = 0.0; double y = 0.0; };
        QVector<ItemPos> items;
        for (const auto& col : allCols) {
            for (const auto& v : doc.collection(col)) {
                auto o = v.toObject();
                if (!o.value("enabled").toBool(true)) continue;
                items.push_back({BlockKey{col, o.value("id").toInt(-1)}, o,
                                 o.value("schemX").toDouble(0.0), o.value("schemY").toDouble(0.0)});
            }
        }
        bool anyAdjusted = false;
        for (int iter = 0; iter < 12; ++iter) {
            bool iterMoved = false;
            for (int i = 0; i < items.size(); ++i) {
                for (int j = i + 1; j < items.size(); ++j) {
                    const QRectF bi = staticPaddedBox(items[i].key.collection, items[i].row, items[i].x, items[i].y, 10.0, 8.0);
                    const QRectF bj = staticPaddedBox(items[j].key.collection, items[j].row, items[j].x, items[j].y, 10.0, 8.0);
                    if (!bi.intersects(bj)) continue;
                    const QRectF inter = bi.intersected(bj);
                    if (inter.width() < inter.height()) {
                        const double shift = 0.5 * inter.width() + 6.0;
                        if (items[i].x <= items[j].x) { items[i].x -= shift; items[j].x += shift; }
                        else { items[i].x += shift; items[j].x -= shift; }
                    } else {
                        const double shift = 0.5 * inter.height() + 6.0;
                        if (items[i].y <= items[j].y) { items[i].y -= shift; items[j].y += shift; }
                        else { items[i].y += shift; items[j].y -= shift; }
                    }
                    iterMoved = true;
                    anyAdjusted = true;
                }
            }
            if (!iterMoved) break;
        }
        if (anyAdjusted) {
            for (auto& it : items) {
                it.row.insert("schemX", std::round(it.x));
                it.row.insert("schemY", std::round(it.y));
                putEntity(it.key.collection, it.row);
            }
        }
    }

    void assignAutoLayout(bool overwriteExisting) {
        const std::set<BlockKey> curSet = currentEnabledEntitySet();
        const bool docSetChanged = (curSet != verifiedEntitySet && !initialLayoutChecked);
        bool forceFullLayout = overwriteExisting;
        if (!forceFullLayout && (!initialLayoutChecked || docSetChanged)) {
            if (hasSchematicLayoutIssues()) forceFullLayout = true;
        }
        initialLayoutChecked = true;
        verifiedEntitySet = curSet;

        if (!forceFullLayout) {
            // 仅为缺少坐标的新增图元分配不重叠的空位
            const QStringList allCols{
                "hydraulicNodes", "hydraulicComponents", "hydraulicCylinders", "hydraulicMotors",
                "powerSupplies", "inverters", "electricMotors", "ehaActuators", "emaActuators"
            };
            for (const auto& col : allCols) {
                for (const auto& v : doc.collection(col)) {
                    auto o = v.toObject();
                    if (!o.value("enabled").toBool(true)) continue;
                    if (!o.contains("schemX") || !o.contains("schemY")) {
                        const BlockKey bk{col, o.value("id").toInt(-1)};
                        const QPointF spot = findNonOverlappingSpot(col, o, QPointF(0.0, 0.0), bk);
                        o.insert("schemX", spot.x());
                        o.insert("schemY", spot.y());
                        putEntity(col, o);
                    }
                }
            }
            resolveRemainingOverlaps();
            return;
        }

        // =====================================================================
        // 工程级机电液拓扑分层与支路排布算法：
        // 1. 液压主回路按前向功率流（油箱/压力源 → 泵 → 母管 → 过滤/减压/管路 → 阀 → A/B腔 → 缸/马达）分层；
        // 2. 旁路元件按 ISO-1219 标准挂接：蓄能器排在目标母管正上方，安全溢流阀排在母管正下方；
        // 3. 超长串联链（>= 10 级）自动折叠为上下双层对齐泳道，保障视口缩放比与文字清晰度；
        // 4. 电气驱动域（直流电源 → 伺服逆变器 → 电机/EHA/EMA）独立成下方泳道，按驱动轴一一对齐。
        // =====================================================================
        std::map<BlockKey, QJsonObject> hydRows;
        std::set<int> tankNodeIds;
        std::set<int> sourceNodeIds;
        for (const auto& v : doc.collection("hydraulicNodes")) {
            auto o = v.toObject();
            if (!o.value("enabled").toBool(true)) continue;
            const int id = o.value("id").toInt(-1);
            hydRows[BlockKey{"hydraulicNodes", id}] = o;
            const QString nt = o.value("nodeType").toString("Chamber");
            if (nt == "Tank") tankNodeIds.insert(id);
            else if (nt == "PressureSource") sourceNodeIds.insert(id);
        }
        for (const auto& v : doc.collection("hydraulicComponents")) {
            auto o = v.toObject();
            if (!o.value("enabled").toBool(true)) continue;
            hydRows[BlockKey{"hydraulicComponents", o.value("id").toInt(-1)}] = o;
        }
        for (const char* col : {"hydraulicCylinders", "hydraulicMotors"}) {
            for (const auto& v : doc.collection(QLatin1String(col))) {
                auto o = v.toObject();
                if (!o.value("enabled").toBool(true)) continue;
                hydRows[BlockKey{QLatin1String(col), o.value("id").toInt(-1)}] = o;
            }
        }

        std::map<int, QVector<BlockKey>> shuntAbove; // 挂在节点正上方（如蓄能器）
        std::map<int, QVector<BlockKey>> shuntBelow; // 挂在节点正下方（如回油箱的安全溢流阀）
        std::set<BlockKey> isShunt;

        for (const auto& [bk, o] : hydRows) {
            if (bk.collection != "hydraulicComponents") continue;
            const QString ct = o.value("componentType").toString();
            if (ct == "Accumulator") {
                const int nid = o.value("targetNodeId").toInt(-1);
                if (hydRows.count(BlockKey{"hydraulicNodes", nid})) {
                    shuntAbove[nid].push_back(bk);
                    isShunt.insert(bk);
                }
            } else if (ct == "ReliefValve") {
                const int inId = o.value("inletNodeId").toInt(-1);
                const int outId = o.value("outletNodeId").toInt(-1);
                if (hydRows.count(BlockKey{"hydraulicNodes", inId}) && !tankNodeIds.count(inId)
                    && (outId < 0 || tankNodeIds.count(outId))) {
                    shuntBelow[inId].push_back(bk);
                    isShunt.insert(bk);
                }
            }
        }

        struct FwdEdge { BlockKey from; BlockKey to; double portBias = 0.0; };
        QVector<FwdEdge> edges;
        const auto addFwdEdge = [&](const BlockKey& u, const BlockKey& v, double bias = 0.0) {
            if (!hydRows.count(u) || !hydRows.count(v) || isShunt.count(u) || isShunt.count(v) || u == v) return;
            // 回油箱仅作为源头列（Stage 0），不把排油回箱边计入前向级数
            if (v.collection == "hydraulicNodes" && tankNodeIds.count(v.id)) return;
            edges.push_back({u, v, bias});
        };

        for (const auto& [bk, o] : hydRows) {
            if (isShunt.count(bk)) continue;
            if (bk.collection == "hydraulicComponents") {
                const QString ct = o.value("componentType").toString();
                if (ct == "Pump") {
                    const int sId = o.value("suctionNodeId").toInt(-1);
                    const int dId = o.value("deliveryNodeId").toInt(-1);
                    if (sId >= 0) addFwdEdge(BlockKey{"hydraulicNodes", sId}, bk);
                    if (dId >= 0) addFwdEdge(bk, BlockKey{"hydraulicNodes", dId});
                } else if (ct == "DirectionalValve" || ct == "ServoValve") {
                    const int pId = o.value("portPNodeId").toInt(-1);
                    const int aId = o.value("portANodeId").toInt(-1);
                    const int bId = o.value("portBNodeId").toInt(-1);
                    if (pId >= 0) addFwdEdge(BlockKey{"hydraulicNodes", pId}, bk);
                    if (aId >= 0) addFwdEdge(bk, BlockKey{"hydraulicNodes", aId}, -0.35);
                    if (bId >= 0) addFwdEdge(bk, BlockKey{"hydraulicNodes", bId}, 0.35);
                } else if (ct == "PortConnection") {
                    const int nid = o.value("targetNodeId").toInt(-1);
                    const QString actCol = o.value("actuatorType").toString("Cylinder") == "Motor"
                                               ? QStringLiteral("hydraulicMotors")
                                               : QStringLiteral("hydraulicCylinders");
                    const int aid = o.value("actuatorId").toInt(-1);
                    const double bias = o.value("actuatorPort").toString("A") == "B" ? 0.35 : -0.35;
                    if (nid >= 0) addFwdEdge(BlockKey{"hydraulicNodes", nid}, bk, bias);
                    if (aid >= 0) addFwdEdge(bk, BlockKey{actCol, aid}, bias);
                } else {
                    const int inId = o.value("inletNodeId").toInt(-1);
                    const int outId = o.value("outletNodeId").toInt(-1);
                    if (inId >= 0) addFwdEdge(BlockKey{"hydraulicNodes", inId}, bk);
                    if (outId >= 0) addFwdEdge(bk, BlockKey{"hydraulicNodes", outId});
                }
            } else if (bk.collection == "hydraulicCylinders" || bk.collection == "hydraulicMotors") {
                if (o.value("supplyMode").toString() == "ExternalCircuit") {
                    const int aId = o.value("portANodeId").toInt(-1);
                    const int bId = o.value("portBNodeId").toInt(-1);
                    if (aId >= 0) addFwdEdge(BlockKey{"hydraulicNodes", aId}, bk, -0.35);
                    if (bId >= 0) addFwdEdge(BlockKey{"hydraulicNodes", bId}, bk, 0.35);
                }
            }
        }

        std::map<BlockKey, int> stage;
        std::set<BlockKey> hasIncoming, hasOutgoing;
        for (const auto& [bk, o] : hydRows) {
            if (!isShunt.count(bk)) stage[bk] = 0;
        }
        for (const auto& e : edges) {
            hasOutgoing.insert(e.from);
            hasIncoming.insert(e.to);
        }
        const int maxRelax = int(stage.size()) + 2;
        for (int iter = 0; iter < maxRelax; ++iter) {
            bool changed = false;
            for (const auto& e : edges) {
                const int cand = std::min(maxRelax, stage[e.from] + 1);
                if (cand > stage[e.to]) {
                    stage[e.to] = cand;
                    changed = true;
                }
            }
            if (!changed) break;
        }

        int maxConnectedStage = 0;
        for (const auto& [bk, s] : stage) {
            if (hasIncoming.count(bk) || hasOutgoing.count(bk)) maxConnectedStage = std::max(maxConnectedStage, s);
        }
        // 为尚未连线的游离液压元件分配合理默认列，避免与油箱列堆叠
        for (auto& [bk, s] : stage) {
            if (hasIncoming.count(bk) || hasOutgoing.count(bk)) continue;
            if (bk.collection == "hydraulicNodes") {
                if (!tankNodeIds.count(bk.id) && !sourceNodeIds.count(bk.id)) s = std::min(2, maxConnectedStage + 1);
            } else if (bk.collection == "hydraulicComponents") {
                const QString ct = hydRows[bk].value("componentType").toString();
                if (ct == "Pump" || ct == "FlowSource") s = 1;
                else if (ct == "PortConnection") s = std::max(2, maxConnectedStage);
                else s = std::max(2, std::min(3, maxConnectedStage + 1));
            } else {
                s = std::max(3, maxConnectedStage + 1);
            }
        }

        int maxStage = 0;
        std::map<int, QVector<BlockKey>> stageBins;
        for (const auto& [bk, s] : stage) {
            stageBins[s].push_back(bk);
            maxStage = std::max(maxStage, s);
        }

        // 重心排序消除同级分支（如前/后伺服阀、A/B油腔、双液压缸）交叉
        std::map<BlockKey, double> orderScore;
        for (int s = 0; s <= maxStage; ++s) {
            auto& vec = stageBins[s];
            std::sort(vec.begin(), vec.end());
            for (int i = 0; i < vec.size(); ++i) orderScore[vec[i]] = double(i);
        }
        for (int pass = 0; pass < 4; ++pass) {
            for (int s = 1; s <= maxStage; ++s) {
                auto& vec = stageBins[s];
                std::map<BlockKey, double> bary;
                for (const auto& bk : vec) {
                    double sum = 0.0;
                    int cnt = 0;
                    for (const auto& e : edges) {
                        if (e.to == bk) {
                            sum += orderScore[e.from] + e.portBias;
                            ++cnt;
                        }
                    }
                    bary[bk] = cnt > 0 ? (sum / cnt) : (orderScore[bk] + 10.0);
                }
                std::stable_sort(vec.begin(), vec.end(), [&](const BlockKey& a, const BlockKey& b) {
                    if (std::abs(bary[a] - bary[b]) > 1e-4) return bary[a] < bary[b];
                    return a < b;
                });
                for (int i = 0; i < vec.size(); ++i) orderScore[vec[i]] = double(i);
            }
        }

        std::map<BlockKey, QPointF> placedHyd;
        double maxHydBottomY = -200.0;
        const bool hasHyd = !hydRows.empty();
        const bool hasElec = !doc.collection("powerSupplies").isEmpty()
                          || !doc.collection("inverters").isEmpty()
                          || !doc.collection("electricMotors").isEmpty()
                          || !doc.collection("ehaActuators").isEmpty()
                          || !doc.collection("emaActuators").isEmpty();

        if (hasHyd) {
            const bool twoTier = (maxStage >= 9);
            int splitStage = maxStage + 1;
            if (twoTier) {
                const int mid = (maxStage + 1) / 2;
                splitStage = mid;
                for (int off : {0, 1, -1, 2, -2}) {
                    const int cand = mid + off;
                    if (cand <= 1 || cand >= maxStage) continue;
                    bool allNodes = !stageBins[cand].isEmpty();
                    for (const auto& bk : stageBins[cand]) {
                        if (bk.collection != "hydraulicNodes") { allNodes = false; break; }
                    }
                    if (allNodes) { splitStage = cand; break; }
                }
            }

            bool tier0HasShuntBelow = false;
            for (int s = 0; s < splitStage; ++s) {
                for (const auto& bk : stageBins[s]) {
                    if (bk.collection == "hydraulicNodes" && !shuntBelow[bk.id].isEmpty()) tier0HasShuntBelow = true;
                }
            }

            const int numTiers = twoTier ? 2 : 1;
            const double tierBaseY[2] = {
                twoTier ? (tier0HasShuntBelow ? -170.0 : -125.0) : (hasElec ? -195.0 : 0.0),
                145.0
            };

            for (int t = 0; t < numTiers; ++t) {
                const int sBegin = (t == 0) ? 0 : splitStage;
                const int sEnd = (t == 0) ? (twoTier ? splitStage - 1 : maxStage) : maxStage;
                QVector<int> activeStages;
                QVector<double> colWidths;
                constexpr double hGap = 54.0;
                double totalW = 0.0;

                for (int s = sBegin; s <= sEnd; ++s) {
                    if (stageBins[s].isEmpty()) continue;
                    double cw = 128.0;
                    for (const auto& bk : stageBins[s]) {
                        cw = std::max(cw, staticCardRect(bk.collection, hydRows[bk]).width());
                        if (bk.collection == "hydraulicNodes") {
                            for (const auto& sa : shuntAbove[bk.id]) cw = std::max(cw, staticCardRect(sa.collection, hydRows[sa]).width());
                            for (const auto& sb : shuntBelow[bk.id]) cw = std::max(cw, staticCardRect(sb.collection, hydRows[sb]).width());
                        }
                    }
                    activeStages.push_back(s);
                    colWidths.push_back(cw);
                    totalW += cw;
                }
                if (!activeStages.isEmpty()) totalW += hGap * (activeStages.size() - 1);

                double curLeft = -0.5 * totalW;
                std::map<int, double> colCenterX;
                for (int i = 0; i < activeStages.size(); ++i) {
                    colCenterX[activeStages[i]] = curLeft + 0.5 * colWidths[i];
                    curLeft += colWidths[i] + hGap;
                }

                // 先计算每列的纵向坐标：成对通道（如双阀→四腔→双作动筒）保持对称水平直连
                const double baseY = tierBaseY[t];
                for (int s : activeStages) {
                    const auto& vec = stageBins[s];
                    const double cx = colCenterX[s];
                    const int n = vec.size();
                    if (n == 1) {
                        placedHyd[vec[0]] = QPointF(cx, baseY);
                    } else if (n == 2 && vec[0].collection == "hydraulicNodes" && vec[1].collection == "hydraulicNodes") {
                        placedHyd[vec[0]] = QPointF(cx, baseY - 46.0);
                        placedHyd[vec[1]] = QPointF(cx, baseY + 46.0);
                    } else if (n == 4 && vec[0].collection == "hydraulicNodes" && vec[3].collection == "hydraulicNodes") {
                        placedHyd[vec[0]] = QPointF(cx, baseY - 148.0);
                        placedHyd[vec[1]] = QPointF(cx, baseY - 56.0);
                        placedHyd[vec[2]] = QPointF(cx, baseY + 56.0);
                        placedHyd[vec[3]] = QPointF(cx, baseY + 148.0);
                    } else {
                        const double stepY = (vec[0].collection == "hydraulicNodes") ? 90.0 : 204.0;
                        const double startY = baseY - 0.5 * (n - 1) * stepY;
                        for (int i = 0; i < n; ++i) {
                            placedHyd[vec[i]] = QPointF(cx, startY + i * stepY);
                        }
                    }
                }

                // 二次纵向微调：使多支路执行器（液压缸/马达）与其连接的 A/B 腔均值中心精准对齐
                for (int s : activeStages) {
                    for (const auto& bk : stageBins[s]) {
                        if (bk.collection != "hydraulicCylinders" && bk.collection != "hydraulicMotors") continue;
                        double sumY = 0.0;
                        int cnt = 0;
                        for (const auto& e : edges) {
                            if (e.to == bk && placedHyd.count(e.from)) { sumY += placedHyd[e.from].y(); ++cnt; }
                        }
                        if (cnt >= 2) placedHyd[bk].setY(sumY / cnt);
                    }
                }

                // 放置旁路元件：蓄能器在目标母管正上方，安全溢流阀在目标母管正下方
                for (int s : activeStages) {
                    for (const auto& bk : stageBins[s]) {
                        if (bk.collection != "hydraulicNodes") continue;
                        const QPointF np = placedHyd[bk];
                        const auto& aboveVec = shuntAbove[bk.id];
                        for (int i = 0; i < aboveVec.size(); ++i) {
                            placedHyd[aboveVec[i]] = QPointF(np.x() + i * 204.0, np.y() - 128.0);
                        }
                        const auto& belowVec = shuntBelow[bk.id];
                        for (int i = 0; i < belowVec.size(); ++i) {
                            placedHyd[belowVec[i]] = QPointF(np.x() + i * 204.0, np.y() + 132.0);
                        }
                    }
                }
            }

            for (const auto& [bk, pt] : placedHyd) {
                auto o = hydRows[bk];
                o.insert("schemX", std::round(pt.x()));
                o.insert("schemY", std::round(pt.y()));
                putEntity(bk.collection, o);
                const QRectF r = staticCardRect(bk.collection, o).translated(pt);
                maxHydBottomY = std::max(maxHydBottomY, r.bottom());
            }
        }

        // =====================================================================
        // 电气驱动泳道：直流母线电源（左）→ 伺服逆变器（中）→ 电机 / EHA / EMA（右）
        // =====================================================================
        if (hasElec) {
            QVector<QJsonObject> supplies, invs, acts;
            QVector<QString> actCols;
            for (const auto& v : doc.collection("powerSupplies")) {
                auto o = v.toObject();
                if (o.value("enabled").toBool(true)) supplies.push_back(o);
            }
            for (const auto& v : doc.collection("inverters")) {
                auto o = v.toObject();
                if (o.value("enabled").toBool(true)) invs.push_back(o);
            }
            for (const char* col : {"electricMotors", "ehaActuators", "emaActuators"}) {
                for (const auto& v : doc.collection(QLatin1String(col))) {
                    auto o = v.toObject();
                    if (o.value("enabled").toBool(true)) {
                        acts.push_back(o);
                        actCols.push_back(QLatin1String(col));
                    }
                }
            }

            constexpr double rowPitch = 108.0;
            const int numRows = std::max({1, invs.size(), acts.size(), supplies.size()});
            const double elecTopY = hasHyd
                ? (maxHydBottomY + 118.0)
                : (-0.5 * (numRows - 1) * rowPitch);

            std::map<int, double> invRowY;
            for (int i = 0; i < invs.size(); ++i) {
                const double ry = elecTopY + i * rowPitch;
                invs[i].insert("schemX", 0.0);
                invs[i].insert("schemY", std::round(ry));
                invRowY[invs[i].value("id").toInt(-1)] = ry;
                putEntity("inverters", invs[i]);
            }

            std::set<int> usedActRows;
            int fallbackRow = 0;
            for (int i = 0; i < acts.size(); ++i) {
                const int invId = acts[i].value("inverterId").toInt(-1);
                double ry = elecTopY + fallbackRow * rowPitch;
                if (acts[i].value("controlMode").toString() == "ExternalInverter" && invRowY.count(invId)) {
                    ry = invRowY[invId];
                } else {
                    while (usedActRows.count(fallbackRow)) ++fallbackRow;
                    ry = elecTopY + fallbackRow * rowPitch;
                    usedActRows.insert(fallbackRow++);
                }
                acts[i].insert("schemX", 320.0);
                acts[i].insert("schemY", std::round(ry));
                putEntity(actCols[i], acts[i]);
            }

            for (int i = 0; i < supplies.size(); ++i) {
                const int sid = supplies[i].value("id").toInt(-1);
                double sumY = 0.0;
                int cnt = 0;
                for (const auto& inv : invs) {
                    if (inv.value("supplyId").toInt(-1) == sid) {
                        sumY += inv.value("schemY").toDouble();
                        ++cnt;
                    }
                }
                const double sy = cnt > 0 ? (sumY / cnt)
                                          : (elecTopY + (supplies.size() == 1 ? 0.5 * (numRows - 1) * rowPitch : i * rowPitch));
                supplies[i].insert("schemX", -320.0);
                supplies[i].insert("schemY", std::round(sy));
                putEntity("powerSupplies", supplies[i]);
            }
        }

        resolveRemainingOverlaps();
    }

    bool tryCompletePickRequest(const BlockKey& clickedKey, const QString& pinKey) {
        if (activePick.target == PickTarget::None) return false;
        QString resolvedPin = pinKey;
        if (activePick.target == PickTarget::HydraulicNode && clickedKey.collection == "hydraulicNodes") {
            resolvedPin = QStringLiteral("node");
        } else if (activePick.target == PickTarget::PowerSupply && clickedKey.collection == "powerSupplies") {
            resolvedPin = QStringLiteral("dcOut");
        } else if (activePick.target == PickTarget::Inverter && clickedKey.collection == "inverters") {
            resolvedPin = QStringLiteral("acOut");
        } else if (activePick.target == PickTarget::HydraulicActuatorPort
                   && (clickedKey.collection == "hydraulicCylinders" || clickedKey.collection == "hydraulicMotors")) {
            if (pinKey == "portANodeId" || pinKey == "A") resolvedPin = QStringLiteral("A");
            else if (pinKey == "portBNodeId" || pinKey == "B") resolvedPin = QStringLiteral("B");
            else {
                if (statusLabel)
                    statusLabel->setText(QStringLiteral("请直接点击执行器左侧高亮的 A 或 B 油口端子。"));
                return true;
            }
        } else {
            if (statusLabel)
                statusLabel->setText(QStringLiteral("所点击对象与当前拾取目标类型不匹配，请点击绿色高亮的目标项（按 Esc 取消）。"));
            return true;
        }

        auto cb = std::move(activePick.onPicked);
        const QString prompt = activePick.promptTitle;
        activePick = {};
        updateBannerAndVisualStates();
        if (cb) cb(clickedKey.collection, clickedKey.id, resolvedPin);
        if (statusLabel) {
            const QString pickedName = doc.entity(clickedKey.collection, clickedKey.id).value("name").toString();
            statusLabel->setText(QStringLiteral("已完成 %1 拾取：%2%3")
                                     .arg(prompt, pickedName,
                                          (resolvedPin == "A" || resolvedPin == "B") ? QStringLiteral(" · %1口").arg(resolvedPin) : QString{}));
        }
        return true;
    }

    bool handlePinClick(const BlockKey& clickedKey, const QString& pinKey) {
        // 若当前处于参数面板发起的拾取模式，优先响应拾取
        if (activePick.target != PickTarget::None) {
            return tryCompletePickRequest(clickedKey, pinKey);
        }

        // 对于液压节点本体，仅在已开启端口连线模式或已有连线起点时作为端口点击；否则允许正常单击选中与拖拽移动
        if (pinKey == "node" && !hasPendingPin && (!wireModeBtn || !wireModeBtn->isChecked())) {
            return false;
        }

        if (!hasPendingPin) {
            hasPendingPin = true;
            pendingBlock = clickedKey;
            pendingPin = pinKey;
            updateBannerAndVisualStates();
            if (statusLabel) {
                statusLabel->setText(QStringLiteral("连线起点已选：%1 (%2) — 请点击图中绿色高亮的目标节点或端口完成连接。")
                                         .arg(doc.entity(clickedKey.collection, clickedKey.id).value("name").toString(),
                                              pinDisplayName(clickedKey, pinKey)));
            }
            return true;
        }

        const BlockKey firstBlock = pendingBlock;
        const QString firstPin = pendingPin;
        hasPendingPin = false;

        if (firstBlock == clickedKey && firstPin == pinKey) {
            updateBannerAndVisualStates();
            if (statusLabel) statusLabel->setText(QStringLiteral("已取消当前连线选择。"));
            return true;
        }

        // Case 0: 端口连接右端 (actuatorEndpoint) <-> 液压缸 / 液压马达 A/B 口
        const auto wirePortConnectionActuator = [&](const BlockKey& pcKey, const BlockKey& actKey, const QString& actPin) -> bool {
            if (pcKey.collection != "hydraulicComponents") return false;
            if (actKey.collection != "hydraulicCylinders" && actKey.collection != "hydraulicMotors") return false;
            if (actPin != "portANodeId" && actPin != "portBNodeId") return false;
            auto pcRow = doc.entity("hydraulicComponents", pcKey.id);
            if (pcRow.value("componentType").toString() != "PortConnection") return false;
            const QString portName = (actPin == "portBNodeId") ? QStringLiteral("B") : QStringLiteral("A");
            pcRow.insert("actuatorType", actKey.collection == "hydraulicMotors" ? QStringLiteral("Motor") : QStringLiteral("Cylinder"));
            pcRow.insert("actuatorId", actKey.id);
            pcRow.insert("actuatorPort", portName);
            putEntity("hydraulicComponents", pcRow);
            commitAndRefresh(QStringLiteral("已连接 %1 至 %2 · %3口")
                                 .arg(pcRow.value("name").toString(),
                                      doc.entity(actKey.collection, actKey.id).value("name").toString(),
                                      portName));
            if (callbacks.onEntitySelected) callbacks.onEntitySelected(pcKey.collection, pcKey.id);
            return true;
        };
        if (firstPin == "actuatorEndpoint" && wirePortConnectionActuator(firstBlock, clickedKey, pinKey)) return true;
        if (pinKey == "actuatorEndpoint" && wirePortConnectionActuator(clickedKey, firstBlock, firstPin)) return true;

        // Case 1: Electrical Supply <-> Inverter
        if ((firstBlock.collection == "powerSupplies" && clickedKey.collection == "inverters") ||
            (clickedKey.collection == "powerSupplies" && firstBlock.collection == "inverters")) {
            const int supId = firstBlock.collection == "powerSupplies" ? firstBlock.id : clickedKey.id;
            const int invId = firstBlock.collection == "inverters" ? firstBlock.id : clickedKey.id;
            auto invRow = doc.entity("inverters", invId);
            invRow.insert("supplyId", supId);
            putEntity("inverters", invRow);
            commitAndRefresh(QStringLiteral("已连接直流电源 [%1] → 伺服逆变器 [%2]。").arg(supId).arg(invId));
            return true;
        }

        // Case 2: Electrical Inverter <-> ElectricMotor / EHA / EMA
        const auto isElecActuator = [](const QString& c) {
            return c == "electricMotors" || c == "ehaActuators" || c == "emaActuators";
        };
        if ((firstBlock.collection == "inverters" && isElecActuator(clickedKey.collection)) ||
            (clickedKey.collection == "inverters" && isElecActuator(firstBlock.collection))) {
            const int invId = firstBlock.collection == "inverters" ? firstBlock.id : clickedKey.id;
            const BlockKey actKey = isElecActuator(firstBlock.collection) ? firstBlock : clickedKey;
            auto actRow = doc.entity(actKey.collection, actKey.id);
            actRow.insert("controlMode", QStringLiteral("ExternalInverter"));
            actRow.insert("inverterId", invId);
            putEntity(actKey.collection, actRow);
            commitAndRefresh(QStringLiteral("已绑定伺服逆变器 [%1] → %2。").arg(invId).arg(actRow.value("name").toString()));
            return true;
        }

        // Case 3: Hydraulic port <-> HydraulicNode
        const auto wireHydPortToNode = [&](const BlockKey& portOwner, const QString& portField, int nodeId) -> bool {
            if (portOwner.collection == "hydraulicNodes" || portField == "node" || portField == "actuatorEndpoint") return false;
            auto ownerRow = doc.entity(portOwner.collection, portOwner.id);
            if (ownerRow.isEmpty()) return false;
            ownerRow.insert(portField, nodeId);
            if (portOwner.collection == "hydraulicCylinders" || portOwner.collection == "hydraulicMotors") {
                ownerRow.insert("supplyMode", QStringLiteral("ExternalCircuit"));
            }
            putEntity(portOwner.collection, ownerRow);
            commitAndRefresh(QStringLiteral("已连接 %1.%2 → 液压节点 %3")
                                 .arg(ownerRow.value("name").toString(),
                                      pinDisplayName(portOwner, portField),
                                      doc.entity("hydraulicNodes", nodeId).value("name").toString()));
            if (callbacks.onEntitySelected && selectedCollection == portOwner.collection && selectedId == portOwner.id)
                callbacks.onEntitySelected(portOwner.collection, portOwner.id);
            return true;
        };
        if (firstBlock.collection == "hydraulicNodes" && clickedKey.collection != "hydraulicNodes") {
            if (wireHydPortToNode(clickedKey, pinKey, firstBlock.id)) return true;
        }
        if (clickedKey.collection == "hydraulicNodes" && firstBlock.collection != "hydraulicNodes") {
            if (wireHydPortToNode(firstBlock, firstPin, clickedKey.id)) return true;
        }

        // Case 4: Two hydraulic component/actuator ports clicked directly -> auto-create intermediate Chamber node
        const auto isHydPortOwner = [](const QString& c) {
            return c == "hydraulicComponents" || c == "hydraulicCylinders" || c == "hydraulicMotors";
        };
        if (isHydPortOwner(firstBlock.collection) && isHydPortOwner(clickedKey.collection)
            && firstPin != "actuatorEndpoint" && pinKey != "actuatorEndpoint") {
            const int newNodeId = allocateId("hydraulicNodes");
            QPointF pA = blockItems.count(firstBlock) ? blockItems[firstBlock]->scenePinPos(firstPin) : QPointF(0, 0);
            QPointF pB = blockItems.count(clickedKey) ? blockItems[clickedKey]->scenePinPos(pinKey) : QPointF(100, 0);
            const QPointF mid = 0.5 * (pA + pB);
            QJsonObject nodeRow{
                {"id", newNodeId},
                {"name", QStringLiteral("连接容腔-%1").arg(newNodeId)},
                {"enabled", true},
                {"nodeType", QStringLiteral("Chamber")},
                {"volumeMl", 80.0},
                {"initialPressureMPa", 1.0}
            };
            const QPointF cleanSpot = findNonOverlappingSpot("hydraulicNodes", nodeRow, mid);
            nodeRow.insert("schemX", cleanSpot.x());
            nodeRow.insert("schemY", cleanSpot.y());
            putEntity("hydraulicNodes", nodeRow);
            auto r1 = doc.entity(firstBlock.collection, firstBlock.id);
            r1.insert(firstPin, newNodeId);
            if (firstBlock.collection != "hydraulicComponents") r1.insert("supplyMode", QStringLiteral("ExternalCircuit"));
            putEntity(firstBlock.collection, r1);

            auto r2 = doc.entity(clickedKey.collection, clickedKey.id);
            r2.insert(pinKey, newNodeId);
            if (clickedKey.collection != "hydraulicComponents") r2.insert("supplyMode", QStringLiteral("ExternalCircuit"));
            putEntity(clickedKey.collection, r2);

            commitAndRefresh(QStringLiteral("已自动创建容腔节点 %1 并连接两端油口").arg(nodeRow.value("name").toString()));
            return true;
        }

        updateBannerAndVisualStates();
        if (statusLabel) {
            statusLabel->setText(QStringLiteral("所选两端端口物理域不匹配（请连接液压油口↔液压节点、端口连接↔执行器油口，或电源↔逆变器↔电机/EHA/EMA）。"));
        }
        return true;
    }

    void handleBlockClicked(const BlockKey& clickedKey) {
        if (activePick.target != PickTarget::None) {
            if (tryCompletePickRequest(clickedKey, {})) return;
        }
        selectedCollection = clickedKey.collection;
        selectedId = clickedKey.id;
        updateBannerAndVisualStates();
        if (callbacks.onEntitySelected) {
            callbacks.onEntitySelected(clickedKey.collection, clickedKey.id);
        }
    }

    void drawWirePath(const BlockKey& a, const BlockKey& b, const QPainterPath& path,
                      const QColor& color, bool dashed = false) {
        auto* halo = scene->addPath(path, QPen(QColor(22, 119, 255, 52), 4.8, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        halo->setZValue(-11.0);
        const bool endpointSelected = (!selectedCollection.isEmpty() && selectedId >= 0)
            && ((a.collection == selectedCollection && a.id == selectedId)
                || (b.collection == selectedCollection && b.id == selectedId));
        halo->setVisible(endpointSelected);

        auto* item = scene->addPath(path, QPen(color, 1.85, dashed ? Qt::DashLine : Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        item->setZValue(-10.0);
        wireItems.push_back({item, halo, a, b});
    }

    void rebuildWires() {
        for (const auto& w : wireItems) {
            if (w.halo) { scene->removeItem(w.halo); delete w.halo; }
            if (w.item) { scene->removeItem(w.item); delete w.item; }
        }
        wireItems.clear();

        // 统计液压区几何包络，计算底部回油总管与左侧跨层回油走廊坐标
        double minHydLeftX = 1e9;
        double maxHydBottomY = -1e9;
        for (const auto& [bk, item] : blockItems) {
            if (bk.collection != "hydraulicNodes" && bk.collection != "hydraulicComponents"
                && bk.collection != "hydraulicCylinders" && bk.collection != "hydraulicMotors") continue;
            const QRectF r = item->cardBodyRect().translated(item->scenePos());
            minHydLeftX = std::min(minHydLeftX, r.left());
            maxHydBottomY = std::max(maxHydBottomY, r.bottom());
        }
        if (minHydLeftX > 1e8) { minHydLeftX = -500.0; maxHydBottomY = 120.0; }
        const double hydReturnBusBaseY = maxHydBottomY + 34.0;
        const double hydLeftCorridorBaseX = minHydLeftX - 34.0;

        int returnWireIdx = 0;
        int tierWrapIdx = 0;
        std::map<std::pair<int, int>, int> nodeSideSlotCount;

        const auto hasHydObstacleBelowTank = [&](int tankNid, double targetY) {
            const BlockKey tk{"hydraulicNodes", tankNid};
            if (!blockItems.count(tk)) return false;
            const auto* tankItem = blockItems.at(tk);
            const double tx = tankItem->scenePos().x();
            const double tankBottom = tankItem->scenePos().y() + tankItem->cardBodyRect().bottom();
            for (const auto& [bk, item] : blockItems) {
                if (bk == tk) continue;
                if (bk.collection != "hydraulicNodes" && bk.collection != "hydraulicComponents"
                    && bk.collection != "hydraulicCylinders" && bk.collection != "hydraulicMotors") continue;
                const QRectF r = item->cardBodyRect().translated(item->scenePos()).adjusted(-14, -8, 14, 10);
                if (r.top() > tankBottom + 2.0 && r.top() < targetY + 8.0 && tx >= r.left() && tx <= r.right()) {
                    return true;
                }
            }
            return false;
        };

        const auto computeInterTierCorridorY = [&](double upperY, double lowerY) {
            const double splitMid = 0.5 * (upperY + lowerY);
            double upperMaxBot = upperY + 38.0;
            double lowerMinTop = lowerY - 38.0;
            for (const auto& [bk, item] : blockItems) {
                if (bk.collection != "hydraulicNodes" && bk.collection != "hydraulicComponents"
                    && bk.collection != "hydraulicCylinders" && bk.collection != "hydraulicMotors") continue;
                const QRectF r = item->cardBodyRect().translated(item->scenePos());
                if (item->scenePos().y() < splitMid) upperMaxBot = std::max(upperMaxBot, r.bottom());
                else lowerMinTop = std::min(lowerMinTop, r.top());
            }
            return 0.5 * (upperMaxBot + lowerMinTop);
        };

        const auto nodeColor = [&](int nid, const QColor& fallback) {
            const auto n = doc.entity("hydraulicNodes", nid);
            const QString nt = n.value("nodeType").toString();
            if (nt == "Tank") return QColor(43, 123, 186);
            if (nt == "PressureSource") return QColor(214, 69, 69);
            return fallback;
        };

        const auto connectToHydNode = [&](const BlockKey& owner, const QString& pinKey, int nid,
                                          const QColor& color, bool isReturnLine = false) {
            if (nid < 0) return;
            const BlockKey nk{"hydraulicNodes", nid};
            if (!blockItems.count(owner) || !blockItems.count(nk)) return;
            auto* ownerItem = blockItems.at(owner);
            auto* nodeItem = blockItems.at(nk);
            const QPointF p1 = ownerItem->scenePinPos(pinKey);
            const QPointF d1 = ownerItem->pinOutwardDir(pinKey);
            const QString nt = doc.entity("hydraulicNodes", nid).value("nodeType").toString("Chamber");

            // 回油管路（阀 T 口 / 溢流阀出口 -> 油箱）：走专用底部回油总管或同层局部回油道，绝不斜穿中间元件
            if (isReturnLine && nt == "Tank") {
                const double localReturnY = ownerItem->scenePos().y() + ownerItem->cardBodyRect().bottom() + 26.0;
                const bool canRiseDirectlyAtTank = (localReturnY > nodeItem->scenePos().y() + nodeItem->cardBodyRect().bottom() + 14.0)
                                                && !hasHydObstacleBelowTank(nid, localReturnY);
                if (canRiseDirectlyAtTank) {
                    const int slot = nodeSideSlotCount[{nid, 1}]++;
                    const double slotOff = (slot == 0) ? 0.0 : ((slot % 2 == 1 ? 1 : -1) * ((slot + 1) / 2) * 14.0);
                    const auto [p2, d2] = nodeItem->sceneHydNodeEdgeAnchor(p1, 1, slotOff);
                    drawWirePath(owner, nk,
                                 makeOrthogonalWirePath(p1, d1, p2, d2, WireRouteKind::TankReturnBottom,
                                                        localReturnY + slot * 9.0),
                                 nodeColor(nid, color));
                } else {
                    const int rIdx = returnWireIdx++;
                    const double busY = hydReturnBusBaseY + rIdx * 10.0;
                    if (!hasHydObstacleBelowTank(nid, busY)) {
                        const int slot = nodeSideSlotCount[{nid, 1}]++;
                        const double slotOff = (slot == 0) ? 0.0 : ((slot % 2 == 1 ? 1 : -1) * ((slot + 1) / 2) * 14.0);
                        const auto [p2, d2] = nodeItem->sceneHydNodeEdgeAnchor(p1, 1, slotOff);
                        drawWirePath(owner, nk,
                                     makeOrthogonalWirePath(p1, d1, p2, d2, WireRouteKind::TankReturnBottom, busY),
                                     nodeColor(nid, color));
                    } else {
                        const int slot = nodeSideSlotCount[{nid, -2}]++;
                        const double slotOff = (slot == 0) ? 0.0 : ((slot % 2 == 1 ? 1 : -1) * ((slot + 1) / 2) * 10.0);
                        const auto [p2, d2] = nodeItem->sceneHydNodeEdgeAnchor(p1, -2, slotOff);
                        drawWirePath(owner, nk,
                                     makeOrthogonalWirePath(p1, d1, p2, d2, WireRouteKind::TankReturnLeft,
                                                            busY, hydLeftCorridorBaseX - rIdx * 10.0),
                                     nodeColor(nid, color));
                    }
                }
                return;
            }

            // 跨层串联折叠连接（上层右端元件出口 -> 下层左端容腔入口）
            if (d1.x() > 0.5 && nodeItem->scenePos().y() - ownerItem->scenePos().y() > 165.0
                && nodeItem->scenePos().x() < p1.x() - 120.0) {
                const double corrY = computeInterTierCorridorY(ownerItem->scenePos().y(), nodeItem->scenePos().y())
                                   + (tierWrapIdx++) * 10.0;
                const auto [p2, d2] = nodeItem->sceneHydNodeEdgeAnchor(p1, -2, 0.0);
                drawWirePath(owner, nk,
                             makeOrthogonalWirePath(p1, d1, p2, d2, WireRouteKind::TierWrap, corrY),
                             nodeColor(nid, color));
                return;
            }

            const auto [p2, d2] = nodeItem->sceneHydNodeEdgeAnchor(ownerItem->scenePos(), 0, 0.0);
            // 当节点在元件左侧（前向供油：节点右缘 -> 元件左口）时从节点引出，确保垂直分流母线比例一致
            const double busFrac = (pinKey == "portPNodeId") ? 0.36 : 0.50;
            if (d2.x() > 0.5 && d1.x() < -0.5) {
                drawWirePath(nk, owner,
                             makeOrthogonalWirePath(p2, d2, p1, d1, WireRouteKind::Standard, 0.0, 0.0, busFrac),
                             nodeColor(nid, color));
            } else {
                drawWirePath(owner, nk,
                             makeOrthogonalWirePath(p1, d1, p2, d2, WireRouteKind::Standard, 0.0, 0.0, busFrac),
                             nodeColor(nid, color));
            }
        };

        for (const auto& v : doc.collection("hydraulicComponents")) {
            const auto o = v.toObject();
            if (!o.value("enabled").toBool(true)) continue;
            const int cid = o.value("id").toInt();
            const BlockKey bk{"hydraulicComponents", cid};
            const QString ct = o.value("componentType").toString();
            if (ct == "Pump") {
                connectToHydNode(bk, "suctionNodeId", o.value("suctionNodeId").toInt(-1), QColor(43, 123, 186), false);
                connectToHydNode(bk, "deliveryNodeId", o.value("deliveryNodeId").toInt(-1), QColor(214, 69, 69), false);
            } else if (ct == "DirectionalValve" || ct == "ServoValve") {
                connectToHydNode(bk, "portPNodeId", o.value("portPNodeId").toInt(-1), QColor(214, 69, 69), false);
                connectToHydNode(bk, "portTNodeId", o.value("portTNodeId").toInt(-1), QColor(43, 123, 186), true);
                connectToHydNode(bk, "portANodeId", o.value("portANodeId").toInt(-1), QColor(217, 130, 43), false);
                connectToHydNode(bk, "portBNodeId", o.value("portBNodeId").toInt(-1), QColor(217, 130, 43), false);
            } else if (ct == "Accumulator") {
                connectToHydNode(bk, "targetNodeId", o.value("targetNodeId").toInt(-1), QColor(28, 138, 168), false);
            } else if (ct == "PortConnection") {
                const int nid = o.value("targetNodeId").toInt(-1);
                connectToHydNode(bk, "targetNodeId", nid, QColor(210, 118, 32), false);
                const QString actCol = o.value("actuatorType").toString("Cylinder") == "Motor"
                                           ? QStringLiteral("hydraulicMotors")
                                           : QStringLiteral("hydraulicCylinders");
                const BlockKey ak{actCol, o.value("actuatorId").toInt(-1)};
                const QString portPin = o.value("actuatorPort").toString("A") == "B" ? QStringLiteral("portBNodeId") : QStringLiteral("portANodeId");
                if (blockItems.count(bk) && blockItems.count(ak)) {
                    const QPointF p1 = blockItems[bk]->scenePinPos("actuatorEndpoint");
                    const QPointF d1 = blockItems[bk]->pinOutwardDir("actuatorEndpoint");
                    const QPointF p2 = blockItems[ak]->scenePinPos(portPin);
                    const QPointF d2 = blockItems[ak]->pinOutwardDir(portPin);
                    drawWirePath(bk, ak,
                                 makeOrthogonalWirePath(p1, d1, p2, d2, WireRouteKind::Standard),
                                 QColor(210, 118, 32), true);
                }
            } else {
                const int inId = o.value("inletNodeId").toInt(-1);
                const int outId = o.value("outletNodeId").toInt(-1);
                const bool outIsTankReturn = (ct == "ReliefValve")
                    || (outId >= 0 && doc.entity("hydraulicNodes", outId).value("nodeType").toString() == "Tank");
                connectToHydNode(bk, "inletNodeId", inId, QColor(214, 69, 69), false);
                connectToHydNode(bk, "outletNodeId", outId, QColor(43, 123, 186), outIsTankReturn);
            }
        }

        for (const char* col : {"hydraulicCylinders", "hydraulicMotors"}) {
            for (const auto& v : doc.collection(QLatin1String(col))) {
                const auto o = v.toObject();
                if (!o.value("enabled").toBool(true) || o.value("supplyMode").toString() != "ExternalCircuit") continue;
                const BlockKey bk{QLatin1String(col), o.value("id").toInt()};
                connectToHydNode(bk, "portANodeId", o.value("portANodeId").toInt(-1), QColor(217, 130, 43), false);
                connectToHydNode(bk, "portBNodeId", o.value("portBNodeId").toInt(-1), QColor(217, 130, 43), false);
            }
        }

        for (const auto& v : doc.collection("inverters")) {
            const auto o = v.toObject();
            if (!o.value("enabled").toBool(true)) continue;
            const int iid = o.value("id").toInt();
            const int sid = o.value("supplyId").toInt(-1);
            const BlockKey ibk{"inverters", iid};
            const BlockKey sbk{"powerSupplies", sid};
            if (sid >= 0 && blockItems.count(ibk) && blockItems.count(sbk) && sbk != ibk) {
                const QPointF p1 = blockItems[sbk]->scenePinPos("dcOut");
                const QPointF d1 = blockItems[sbk]->pinOutwardDir("dcOut");
                const QPointF p2 = blockItems[ibk]->scenePinPos("supplyId");
                const QPointF d2 = blockItems[ibk]->pinOutwardDir("supplyId");
                drawWirePath(sbk, ibk,
                             makeOrthogonalWirePath(p1, d1, p2, d2, WireRouteKind::Standard, 0.0, 0.0, 0.44),
                             QColor(132, 82, 198));
            }
        }

        for (const char* col : {"electricMotors", "ehaActuators", "emaActuators"}) {
            for (const auto& v : doc.collection(QLatin1String(col))) {
                const auto o = v.toObject();
                if (!o.value("enabled").toBool(true) || o.value("controlMode").toString() != "ExternalInverter") continue;
                const int iid = o.value("inverterId").toInt(-1);
                const BlockKey abk{QLatin1String(col), o.value("id").toInt()};
                const BlockKey ibk{"inverters", iid};
                if (iid >= 0 && blockItems.count(abk) && blockItems.count(ibk)) {
                    const QPointF p1 = blockItems[ibk]->scenePinPos("acOut");
                    const QPointF d1 = blockItems[ibk]->pinOutwardDir("acOut");
                    const QPointF p2 = blockItems[abk]->scenePinPos("inverterId");
                    const QPointF d2 = blockItems[abk]->pinOutwardDir("inverterId");
                    drawWirePath(ibk, abk,
                                 makeOrthogonalWirePath(p1, d1, p2, d2, WireRouteKind::Standard, 0.0, 0.0, 0.50),
                                 QColor(42, 152, 102));
                }
            }
        }
        updateRubberBand(lastMouseScenePos);
    }

    void updateTelemetryLabels() {
        for (auto& kv : blockItems) {
            kv.second->telemetry = formatTelemetryBadge(solvedResult, kv.first.collection, kv.first.id, frameIndex);
            kv.second->update();
        }
        if (frameTimeLabel && solvedResult && frameIndex >= 0 && std::size_t(frameIndex) < solvedResult->frames.size()) {
            frameTimeLabel->setText(QStringLiteral("t = %1 s").arg(solvedResult->frames[std::size_t(frameIndex)].seconds, 0, 'f', 3));
        }
    }

    void rebuildScene(bool fitView) {
        deferredRebuildPending = false;
        const bool preserveCamera = (!fitView && view && view->viewport() && view->viewport()->width() > 40);
        const QPointF savedViewCenter = preserveCamera
            ? view->mapToScene(view->viewport()->rect().center())
            : QPointF(0.0, 0.0);

        assignAutoLayout(false);
        rubberBandItem = nullptr;
        scene->clear();
        blockItems.clear();
        wireItems.clear();

        std::map<BlockKey, int> diagSeverity;
        if (diagnosticsHighlighted) {
            for (const auto& item : lastReport.items) {
                if (item.collection.isEmpty() || item.entityId < 0) continue;
                const int sev = item.severity == MotionDiagnosticItem::Severity::Error ? 2
                              : item.severity == MotionDiagnosticItem::Severity::Warning ? 1 : 0;
                if (sev > 0) {
                    BlockKey k{item.collection, item.entityId};
                    diagSeverity[k] = std::max(diagSeverity[k], sev);
                }
            }
        }

        const QStringList allCols{
            "hydraulicNodes", "hydraulicComponents", "hydraulicCylinders", "hydraulicMotors",
            "powerSupplies", "inverters", "electricMotors", "ehaActuators", "emaActuators"
        };

        for (const auto& col : allCols) {
            for (const auto& v : doc.collection(col)) {
                const auto o = v.toObject();
                if (!o.value("enabled").toBool(true)) continue;
                BlockKey k{col, o.value("id").toInt()};
                auto* blk = new SchematicBlockItem(k, o, doc);
                blk->severity = diagSeverity.count(k) ? diagSeverity[k] : 0;
                blk->telemetry = formatTelemetryBadge(solvedResult, col, k.id, frameIndex);
                blk->setPos(o.value("schemX").toDouble(0.0), o.value("schemY").toDouble(0.0));
                blk->onMovedCommit = [this](const BlockKey& key, const QPointF& newPos) {
                    auto row = doc.entity(key.collection, key.id);
                    if (row.isEmpty()) return;
                    row.insert("schemX", newPos.x());
                    row.insert("schemY", newPos.y());
                    putEntity(key.collection, row);
                    rebuildWires();
                    if (callbacks.commitDocument) {
                        NativeMotionDocument copy = doc;
                        callbacks.commitDocument(std::move(copy));
                    }
                };
                blk->onClicked = [this](const BlockKey& key) {
                    handleBlockClicked(key);
                };
                blk->onDoubleClicked = [this](const BlockKey& key) {
                    handleBlockClicked(key);
                    if (callbacks.openEntityEditor) callbacks.openEntityEditor(key.collection, key.id);
                };
                blk->onPinClicked = [this](const BlockKey& key, const QString& pinKey) {
                    inPinMouseDispatch = true;
                    const bool handled = handlePinClick(key, pinKey);
                    inPinMouseDispatch = false;
                    return handled;
                };
                QObject::connect(blk, &QGraphicsObject::xChanged, scene, [this] { rebuildWires(); });
                QObject::connect(blk, &QGraphicsObject::yChanged, scene, [this] { rebuildWires(); });
                scene->addItem(blk);
                blockItems[k] = blk;
            }
        }

        rebuildWires();
        updateBannerAndVisualStates();
        const QRectF minSheet(-960.0, -640.0, 1920.0, 1280.0);
        const QRectF rawBounds = blockItems.empty()
            ? minSheet
            : scene->itemsBoundingRect().adjusted(-220, -160, 220, 160).united(minSheet);
        scene->setSceneRect(rawBounds);
        if (fitView && !blockItems.empty()) {
            fitSceneComfortably();
        } else if (preserveCamera) {
            view->centerOn(savedViewCenter);
        }
    }

    void fitSceneComfortably() {
        if (!view || !scene || blockItems.empty()) {
            if (view) {
                view->resetTransform();
                view->centerOn(0.0, 0.0);
            }
            return;
        }
        const bool hadBand = rubberBandItem && rubberBandItem->isVisible();
        if (rubberBandItem) rubberBandItem->setVisible(false);
        const QRectF fitBounds = scene->itemsBoundingRect().adjusted(-48, -38, 48, 38);
        if (rubberBandItem) rubberBandItem->setVisible(hadBand);
        scene->setSceneRect(fitBounds.adjusted(-260, -180, 260, 180).united(QRectF(-960.0, -640.0, 1920.0, 1280.0)));
        view->resetTransform();
        if (view->viewport()->width() >= 160 && view->viewport()->height() >= 120) {
            view->fitInView(fitBounds, Qt::KeepAspectRatio);
            const double curScale = view->transform().m11();
            if (curScale > 1.2) {
                view->resetTransform();
                view->scale(1.2, 1.2);
            }
            view->centerOn(fitBounds.center());
        }
    }

    int createAndPlaceEntity(const QString& col, const QString& subType,
                             const QPointF& targetScenePos, bool ensureInView) {
        if (!callbacks.createDefaultEntity) return -1;
        auto created = callbacks.createDefaultEntity(doc, col, subType);
        if (created.isEmpty()) return -1;
        const int createdId = created.value("id").toInt(-1);
        QSet<QString> usedNames;
        for (const auto& v : doc.collection(col)) {
            const auto o = v.toObject();
            if (o.value("id").toInt(-1) != createdId)
                usedNames.insert(o.value("name").toString().trimmed());
        }
        const QString baseName = created.value("name").toString().trimmed();
        if (!baseName.isEmpty() && usedNames.contains(baseName)) {
            for (int sfx = 2; sfx < 10000; ++sfx) {
                const QString cand = QStringLiteral("%1_%2").arg(baseName).arg(sfx);
                if (!usedNames.contains(cand)) {
                    created.insert("name", cand);
                    break;
                }
            }
        }
        const QPointF cleanSpot = findNonOverlappingSpot(col, created, targetScenePos, BlockKey{col, createdId});
        created.insert("schemX", cleanSpot.x());
        created.insert("schemY", cleanSpot.y());
        putEntity(col, created);
        initialLayoutChecked = true;
        verifiedEntitySet.insert(BlockKey{col, createdId});
        selectedCollection = col;
        selectedId = createdId;
        commitAndRefresh(QStringLiteral("已添加：%1").arg(formatEntityBrief(col, created)));
        if (ensureInView && view) {
            if (auto it = blockItems.find(BlockKey{col, createdId}); it != blockItems.end() && it->second)
                view->ensureVisible(it->second, 90, 70);
        }
        if (callbacks.onEntitySelected && createdId >= 0)
            callbacks.onEntitySelected(col, createdId);
        return createdId;
    }
};

MultiphysicsSchematicDialog::MultiphysicsSchematicDialog(const NativeMotionDocument& initialDocument,
                                                         const RigidResult* solvedResult,
                                                         int initialFrameIndex,
                                                         Callbacks callbacks,
                                                         QWidget* parent)
    : MechMainWindow::mFramelessDialog(parent), m_impl(std::make_unique<Impl>())
{
    setObjectName(QStringLiteral("multiphysicsSchematicDialog"));
    setProperty(MechMainWindow::ThemeManager::kSelfStyledProp, true);
    setWindowTitle(tr("机电液回路原理图与拓扑工作台"));
    resize(1180, 740);
    setMinimumSize(980, 540);

    m_impl->doc = initialDocument;
    m_impl->solvedResult = solvedResult;
    m_impl->frameIndex = std::max(0, initialFrameIndex);
    m_impl->callbacks = std::move(callbacks);
    if (m_impl->callbacks.runDiagnostics) {
        m_impl->lastReport = m_impl->callbacks.runDiagnostics(m_impl->doc);
    }

    const QString fontFam = MxFunctions::UiMetrics::uiFontFamily();
    const int bodyFontPx = MxFunctions::UiMetrics::bodyFontSize();
    const int btnFontPx = bodyFontPx;
    const int btnOuterH = std::max(28, MxFunctions::UiMetrics::controlHeight() + 2);
    const int btnInnerH = btnOuterH - 2;
    const int radiusPx = MxFunctions::UiMetrics::zoneRadius();

    QFont bodyFont(fontFam);
    bodyFont.setPixelSize(bodyFontPx);
    bodyFont.setWeight(QFont::Normal);
    setFont(bodyFont);

    QFont btnFont(fontFam);
    btnFont.setPixelSize(btnFontPx);
    btnFont.setWeight(QFont::Normal);

    QFont boldBtnFont = btnFont;
    boldBtnFont.setWeight(QFont::Bold);
    const QFontMetrics btnFm(boldBtnFont);

    QFont sectionFont(fontFam);
    sectionFont.setPixelSize(bodyFontPx);
    sectionFont.setWeight(QFont::Bold);

    auto* content = new QWidget(this);
    content->setObjectName(QStringLiteral("multiphysicsSchematicContent"));
    content->setFont(bodyFont);
    content->setStyleSheet(QStringLiteral(
        "QWidget#multiphysicsSchematicContent { background-color:%1; color:%2; font-family:'%3'; font-size:%4px; }"
        "QLabel { font-family:'%3'; font-size:%4px; color:%2; background:transparent; border:none; }")
        .arg(MxFunctions::UiPalette::surfaceHex(),
             MxFunctions::UiPalette::textHex(),
             fontFam)
        .arg(bodyFontPx));
    setContentWidget(content);

    const auto styleActionBtn = [&](QPushButton* btn, ToolbarGlyph glyph, bool accentToggle = false) {
        const bool dark = MxFunctions::UiPalette::theme() == MxFunctions::UiPalette::Theme::Dark;
        btn->setProperty("mxBtnNoTheme", true);
        btn->setFont(accentToggle ? boldBtnFont : btnFont);
        btn->setCursor(Qt::PointingHandCursor);
        btn->setIcon(makeToolbarVectorIcon(glyph, accentToggle ? MxFunctions::UiPalette::primary()
                                                               : (dark ? QColor(226, 232, 240) : QColor(51, 65, 85))));
        btn->setIconSize(QSize(14, 14));
        const int contentW = std::max(54, btnFm.horizontalAdvance(btn->text()) + 34);
        const int outerW = contentW + 2;
        btn->setMinimumSize(outerW, btnOuterH);
        btn->setFixedHeight(btnOuterH);
        btn->setSizePolicy(QSizePolicy::Minimum, QSizePolicy::Fixed);

        const QString qss = accentToggle
            ? QStringLiteral(
                  "QPushButton { font-family:'%1'; font-size:%2px; font-weight:bold;"
                  " min-width:%3px; height:%4px; min-height:%4px; padding:0px 8px;"
                  " color:%5; background-color:%6; border:1px solid %7; border-radius:%11px; }"
                  "QPushButton:hover { background-color:%8; border-color:%5; }"
                  "QPushButton:checked { color:%10; background-color:%5; border:1px solid %5; }"
                  "QPushButton:checked:hover { background-color:%9; }")
                  .arg(fontFam)
                  .arg(btnFontPx)
                  .arg(contentW)
                  .arg(btnInnerH)
                  .arg(MxFunctions::UiPalette::primaryHex(),
                       MxFunctions::UiPalette::surfaceHex(),
                       MxFunctions::UiPalette::borderHex(),
                       MxFunctions::UiPalette::hoverHex(),
                       MxFunctions::UiPalette::actionHex(),
                       MxFunctions::UiPalette::onActionHex())
                  .arg(radiusPx)
            : QStringLiteral(
                  "QPushButton { font-family:'%1'; font-size:%2px; font-weight:normal;"
                  " min-width:%3px; height:%4px; min-height:%4px; padding:0px 8px;"
                  " color:%5; background-color:%6; border:1px solid %7; border-radius:%12px; }"
                  "QPushButton:hover { background-color:%8; border-color:%9; }"
                  "QPushButton:pressed { background-color:%10; color:%11; border-color:%9; }")
                  .arg(fontFam)
                  .arg(btnFontPx)
                  .arg(contentW)
                  .arg(btnInnerH)
                  .arg(MxFunctions::UiPalette::textHex(),
                       MxFunctions::UiPalette::surfaceHex(),
                       MxFunctions::UiPalette::borderHex(),
                       MxFunctions::UiPalette::hoverHex(),
                       MxFunctions::UiPalette::primaryHex(),
                       MxFunctions::UiPalette::selectedHex(),
                       MxFunctions::UiPalette::selectedTextHex())
                  .arg(radiusPx);
        btn->setStyleSheet(qss);
    };

    const QString sectionLabelQss = QStringLiteral(
        "QLabel { font-family:'%1'; font-size:%2px; font-weight:bold; color:%3; background:transparent; border:none; }")
        .arg(fontFam)
        .arg(bodyFontPx)
        .arg(MxFunctions::UiPalette::labelHex());

    const auto makeSectionTag = [&](const QString& text, QWidget* host) {
        auto* lbl = new QLabel(text, host);
        lbl->setProperty("mxLblNoTheme", true);
        lbl->setFont(sectionFont);
        lbl->setStyleSheet(sectionLabelQss);
        return lbl;
    };

    const auto makeDivider = [&](QWidget* host) {
        auto* sep = new QFrame(host);
        sep->setFrameShape(QFrame::VLine);
        sep->setFixedWidth(1);
        sep->setFixedHeight(btnOuterH - 8);
        sep->setStyleSheet(QStringLiteral("background-color:%1; border:none;").arg(MxFunctions::UiPalette::borderHex()));
        return sep;
    };

    auto* rootLayout = new QVBoxLayout(content);
    rootLayout->setContentsMargins(12, 10, 12, 10);
    rootLayout->setSpacing(8);

    auto* toolbar = new QFrame(content);
    toolbar->setObjectName(QStringLiteral("schematicToolbar"));
    toolbar->setStyleSheet(QStringLiteral(
        "QFrame#schematicToolbar { background-color:%1; border:1px solid %2; border-radius:%3px; }")
        .arg(MxFunctions::UiPalette::panelHex(), MxFunctions::UiPalette::borderHex())
        .arg(radiusPx));
    auto* toolRow = new QHBoxLayout(toolbar);
    toolRow->setContentsMargins(10, 6, 10, 6);
    toolRow->setSpacing(6);

    m_impl->wireModeBtn = new QPushButton(tr("端口连线"), toolbar);
    m_impl->wireModeBtn->setObjectName(QStringLiteral("schemWireModeButton"));
    m_impl->wireModeBtn->setCheckable(true);
    styleActionBtn(m_impl->wireModeBtn, ToolbarGlyph::WireMode, true);
    toolRow->addWidget(m_impl->wireModeBtn);
    connect(m_impl->wireModeBtn, &QPushButton::toggled, this, [this](bool on) {
        const bool dark = MxFunctions::UiPalette::theme() == MxFunctions::UiPalette::Theme::Dark;
        m_impl->wireModeBtn->setIcon(makeToolbarVectorIcon(
            ToolbarGlyph::WireMode, on ? MxFunctions::UiPalette::onAction()
                                       : (dark ? QColor(96, 165, 250) : MxFunctions::UiPalette::primary())));
        m_impl->hasPendingPin = false;
        m_impl->view->setDragMode(on ? QGraphicsView::NoDrag : QGraphicsView::ScrollHandDrag);
        m_impl->statusLabel->setText(on ? tr("端口连线已开启：依次点击起点端口与绿色高亮目标即可连接。")
                                        : tr("浏览与编辑模式：单击图元联动模型树，双击打开参数面板，点击端子亦可直接连线。"));
        m_impl->updateBannerAndVisualStates();
    });

    auto* checkBtn = new QPushButton(tr("回路检查"), toolbar);
    checkBtn->setObjectName(QStringLiteral("schemCheckButton"));
    styleActionBtn(checkBtn, ToolbarGlyph::CircuitCheck, false);
    toolRow->addWidget(checkBtn);
    connect(checkBtn, &QPushButton::clicked, this, [this] {
        if (m_impl->callbacks.runDiagnostics) {
            m_impl->diagnosticsHighlighted = true;
            m_impl->lastReport = m_impl->callbacks.runDiagnostics(m_impl->doc);
            m_impl->rebuildScene(false);
            m_impl->statusLabel->setText(
                tr("回路检查完成：错误 %1 项，警告 %2 项。")
                    .arg(m_impl->lastReport.errorCount)
                    .arg(m_impl->lastReport.warningCount));
        }
    });

    toolRow->addSpacing(2);
    toolRow->addWidget(makeDivider(toolbar));
    toolRow->addSpacing(2);

    auto* autoLayoutBtn = new QPushButton(tr("自动排布"), toolbar);
    autoLayoutBtn->setObjectName(QStringLiteral("schemAutoLayoutButton"));
    styleActionBtn(autoLayoutBtn, ToolbarGlyph::AutoLayout, false);
    toolRow->addWidget(autoLayoutBtn);
    connect(autoLayoutBtn, &QPushButton::clicked, this, [this] {
        m_impl->assignAutoLayout(true);
        m_impl->commitAndRefresh(tr("已按机电液拓扑层级重新排布原理图。"));
        m_impl->fitSceneComfortably();
    });

    auto* fitBtn = new QPushButton(tr("适屏"), toolbar);
    fitBtn->setObjectName(QStringLiteral("schemFitViewButton"));
    styleActionBtn(fitBtn, ToolbarGlyph::FitView, false);
    toolRow->addWidget(fitBtn);

    auto* zoomInBtn = new QPushButton(tr("放大"), toolbar);
    zoomInBtn->setObjectName(QStringLiteral("schemZoomInButton"));
    styleActionBtn(zoomInBtn, ToolbarGlyph::ZoomIn, false);
    toolRow->addWidget(zoomInBtn);

    auto* zoomOutBtn = new QPushButton(tr("缩小"), toolbar);
    zoomOutBtn->setObjectName(QStringLiteral("schemZoomOutButton"));
    styleActionBtn(zoomOutBtn, ToolbarGlyph::ZoomOut, false);
    toolRow->addWidget(zoomOutBtn);

    auto* resetZoomBtn = new QPushButton(tr("100%"), toolbar);
    resetZoomBtn->setObjectName(QStringLiteral("schemResetZoomButton"));
    styleActionBtn(resetZoomBtn, ToolbarGlyph::ResetZoom, false);
    toolRow->addWidget(resetZoomBtn);

    toolRow->addSpacing(2);
    toolRow->addWidget(makeDivider(toolbar));
    toolRow->addSpacing(2);

    auto* exportBtn = new QPushButton(tr("导出 PNG"), toolbar);
    exportBtn->setObjectName(QStringLiteral("schemExportPngButton"));
    styleActionBtn(exportBtn, ToolbarGlyph::ExportPng, false);
    toolRow->addWidget(exportBtn);
    connect(exportBtn, &QPushButton::clicked, this, [this] {
        const QString path = QFileDialog::getSaveFileName(this, tr("导出机电液原理图"), QStringLiteral("circuit-schematic.png"), tr("PNG 图像 (*.png)"));
        if (!path.isEmpty()) exportPng(path);
    });

    toolRow->addStretch(1);
    auto* toolbarHint = new QLabel(tr("拖拽或单击入图 · 点击端子连线 · 双击设参"), toolbar);
    toolbarHint->setProperty("mxLblNoTheme", true);
    toolbarHint->setStyleSheet(QStringLiteral(
        "QLabel { font-family:'%1'; font-size:%2px; color:%3; background:transparent; border:none; }")
        .arg(fontFam)
        .arg(std::max(11, MxFunctions::UiMetrics::helperFontSize()))
        .arg(MxFunctions::UiPalette::mutedHex()));
    toolRow->addWidget(toolbarHint);
    rootLayout->addWidget(toolbar);

    // 主工作区：左侧标准图形符号元件库（支持拖拽与点击） + 右侧制图画布
    auto* workspaceRow = new QHBoxLayout;
    workspaceRow->setContentsMargins(0, 0, 0, 0);
    workspaceRow->setSpacing(8);

    auto* paletteFrame = new QFrame(content);
    paletteFrame->setObjectName(QStringLiteral("schematicPalettePanel"));
    paletteFrame->setFixedWidth(226);
    paletteFrame->setStyleSheet(QStringLiteral(
        "QFrame#schematicPalettePanel { background-color:%1; border:1px solid %2; border-radius:%3px; }")
        .arg(MxFunctions::UiPalette::panelHex(), MxFunctions::UiPalette::borderHex())
        .arg(radiusPx));
    auto* paletteCol = new QVBoxLayout(paletteFrame);
    paletteCol->setContentsMargins(8, 8, 8, 8);
    paletteCol->setSpacing(6);

    auto* paletteHeader = new QHBoxLayout;
    paletteHeader->setContentsMargins(2, 0, 2, 0);
    auto* paletteTitle = makeSectionTag(tr("图形元件库"), paletteFrame);
    auto* paletteSub = new QLabel(tr("拖拽 / 点击"), paletteFrame);
    paletteSub->setProperty("mxLblNoTheme", true);
    paletteSub->setStyleSheet(QStringLiteral(
        "QLabel { font-family:'%1'; font-size:%2px; color:%3; background:transparent; border:none; }")
        .arg(fontFam)
        .arg(std::max(10, MxFunctions::UiMetrics::helperFontSize() - 1))
        .arg(MxFunctions::UiPalette::mutedHex()));
    paletteHeader->addWidget(paletteTitle);
    paletteHeader->addStretch(1);
    paletteHeader->addWidget(paletteSub);
    paletteCol->addLayout(paletteHeader);

    auto* searchEdit = new QLineEdit(paletteFrame);
    searchEdit->setObjectName(QStringLiteral("schemPaletteSearchEdit"));
    searchEdit->setPlaceholderText(tr("筛选元件名称..."));
    searchEdit->setClearButtonEnabled(true);
    searchEdit->setFixedHeight(26);
    searchEdit->setStyleSheet(QStringLiteral(
        "QLineEdit { font-family:'%1'; font-size:%2px; color:%3; background-color:%4;"
        " border:1px solid %5; border-radius:%6px; padding:0px 6px; }"
        "QLineEdit:focus { border:1px solid %7; }")
        .arg(fontFam)
        .arg(std::max(11, bodyFontPx - 1))
        .arg(MxFunctions::UiPalette::textHex(),
             MxFunctions::UiPalette::surfaceHex(),
             MxFunctions::UiPalette::borderHex())
        .arg(radiusPx)
        .arg(MxFunctions::UiPalette::primaryHex()));
    paletteCol->addWidget(searchEdit);

    auto* paletteScroll = new QScrollArea(paletteFrame);
    paletteScroll->setObjectName(QStringLiteral("schematicPaletteScroll"));
    paletteScroll->setWidgetResizable(true);
    paletteScroll->setFrameShape(QFrame::NoFrame);
    paletteScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    paletteScroll->setStyleSheet(QStringLiteral(
        "QScrollArea#schematicPaletteScroll { background:transparent; border:none; }"
        "QScrollBar:vertical { background:transparent; width:6px; margin:0px; }"
        "QScrollBar::handle:vertical { background:%1; min-height:24px; border-radius:3px; }"
        "QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical { height:0px; }")
        .arg(MxFunctions::UiPalette::borderHex()));

    auto* scrollHost = new QWidget(paletteScroll);
    scrollHost->setStyleSheet(QStringLiteral("background:transparent;"));
    auto* groupsLayout = new QVBoxLayout(scrollHost);
    groupsLayout->setContentsMargins(0, 2, 2, 4);
    groupsLayout->setSpacing(8);

    struct PaletteEntrySpec {
        QString objName;
        QString label;
        QString col;
        QString subType;
    };
    struct PaletteGroupBox {
        QLabel* header = nullptr;
        QWidget* gridHost = nullptr;
        QGridLayout* grid = nullptr;
        QVector<SchematicPaletteTile*> tiles;
    };
    auto sharedGroups = std::make_shared<QVector<PaletteGroupBox>>();

    const auto addPaletteSection = [&](const QString& groupTitle, const QVector<PaletteEntrySpec>& entries) {
        PaletteGroupBox gb;
        gb.header = new QLabel(groupTitle, scrollHost);
        gb.header->setProperty("mxLblNoTheme", true);
        gb.header->setStyleSheet(QStringLiteral(
            "QLabel { font-family:'%1'; font-size:%2px; font-weight:bold; color:%3; padding:2px 2px 0px 2px; background:transparent; border:none; }")
            .arg(fontFam)
            .arg(std::max(11, MxFunctions::UiMetrics::helperFontSize()))
            .arg(MxFunctions::UiPalette::mutedHex()));
        groupsLayout->addWidget(gb.header);

        gb.gridHost = new QWidget(scrollHost);
        gb.grid = new QGridLayout(gb.gridHost);
        gb.grid->setContentsMargins(0, 0, 0, 0);
        gb.grid->setHorizontalSpacing(5);
        gb.grid->setVerticalSpacing(5);
        gb.grid->setColumnStretch(0, 1);
        gb.grid->setColumnStretch(1, 1);

        for (int i = 0; i < entries.size(); ++i) {
            const auto& sp = entries[i];
            auto* tile = new SchematicPaletteTile(sp.label, sp.col, sp.subType, gb.gridHost);
            tile->setObjectName(sp.objName);
            connect(tile, &QPushButton::clicked, this, [this, col = sp.col, sub = sp.subType] {
                const QPointF center = m_impl->view
                    ? m_impl->view->mapToScene(m_impl->view->viewport()->rect().center())
                    : QPointF(0.0, 0.0);
                m_impl->createAndPlaceEntity(col, sub, center, true);
                raise();
            });
            gb.grid->addWidget(tile, i / 2, i % 2);
            gb.tiles.push_back(tile);
        }
        groupsLayout->addWidget(gb.gridHost);
        sharedGroups->push_back(gb);
    };

    addPaletteSection(tr("液压油源与执行"), {
        {QStringLiteral("schemAddTankBtn"),           tr("油箱"),       QStringLiteral("hydraulicNodes"),      QStringLiteral("Tank")},
        {QStringLiteral("schemAddPressureSourceBtn"), tr("压力源"),     QStringLiteral("hydraulicNodes"),      QStringLiteral("PressureSource")},
        {QStringLiteral("schemAddChamberBtn"),        tr("液压容腔"),   QStringLiteral("hydraulicNodes"),      QStringLiteral("Chamber")},
        {QStringLiteral("schemAddPumpBtn"),           tr("定量泵"),     QStringLiteral("hydraulicComponents"), QStringLiteral("Pump")},
        {QStringLiteral("schemAddFlowSourceBtn"),     tr("流量源"),     QStringLiteral("hydraulicComponents"), QStringLiteral("FlowSource")},
        {QStringLiteral("schemAddCylinderBtn"),       tr("液压缸"),     QStringLiteral("hydraulicCylinders"),  QString()},
        {QStringLiteral("schemAddHydMotorBtn"),       tr("液压马达"),   QStringLiteral("hydraulicMotors"),     QString()}
    });

    addPaletteSection(tr("液压控制阀"), {
        {QStringLiteral("schemAddDirValveBtn"),       tr("换向阀"),     QStringLiteral("hydraulicComponents"), QStringLiteral("DirectionalValve")},
        {QStringLiteral("schemAddServoValveBtn"),     tr("电液伺服阀"), QStringLiteral("hydraulicComponents"), QStringLiteral("ServoValve")},
        {QStringLiteral("schemAddReliefBtn"),         tr("溢流阀"),     QStringLiteral("hydraulicComponents"), QStringLiteral("ReliefValve")},
        {QStringLiteral("schemAddReducingBtn"),       tr("减压阀"),     QStringLiteral("hydraulicComponents"), QStringLiteral("PressureReducingValve")},
        {QStringLiteral("schemAddSequenceBtn"),       tr("顺序阀"),     QStringLiteral("hydraulicComponents"), QStringLiteral("SequenceValve")},
        {QStringLiteral("schemAddCheckValveBtn"),     tr("单向阀"),     QStringLiteral("hydraulicComponents"), QStringLiteral("CheckValve")},
        {QStringLiteral("schemAddThrottleBtn"),       tr("节流阀"),     QStringLiteral("hydraulicComponents"), QStringLiteral("ThrottleValve")}
    });

    addPaletteSection(tr("液压管路与附件"), {
        {QStringLiteral("schemAddAccBtn"),            tr("蓄能器"),     QStringLiteral("hydraulicComponents"), QStringLiteral("Accumulator")},
        {QStringLiteral("schemAddFilterBtn"),         tr("过滤器"),     QStringLiteral("hydraulicComponents"), QStringLiteral("Filter")},
        {QStringLiteral("schemAddPipeBtn"),           tr("液压管路"),   QStringLiteral("hydraulicComponents"), QStringLiteral("Pipe")},
        {QStringLiteral("schemAddPortConnBtn"),       tr("端口连接"),   QStringLiteral("hydraulicComponents"), QStringLiteral("PortConnection")}
    });

    addPaletteSection(tr("电气与集成作动"), {
        {QStringLiteral("schemAddSupplyBtn"),         tr("直流电源"),   QStringLiteral("powerSupplies"),       QString()},
        {QStringLiteral("schemAddInverterBtn"),       tr("伺服逆变器"), QStringLiteral("inverters"),           QString()},
        {QStringLiteral("schemAddElecMotorBtn"),      tr("伺服电机"),   QStringLiteral("electricMotors"),      QString()},
        {QStringLiteral("schemAddEhaBtn"),            tr("EHA作动器"),  QStringLiteral("ehaActuators"),        QString()},
        {QStringLiteral("schemAddEmaBtn"),            tr("EMA作动器"),  QStringLiteral("emaActuators"),        QString()}
    });

    groupsLayout->addStretch(1);
    paletteScroll->setWidget(scrollHost);
    paletteCol->addWidget(paletteScroll, 1);

    connect(searchEdit, &QLineEdit::textChanged, this, [sharedGroups](const QString& rawQuery) {
        const QString q = rawQuery.trimmed();
        for (auto& gb : *sharedGroups) {
            QVector<SchematicPaletteTile*> visibleTiles;
            for (auto* tile : gb.tiles) {
                const bool match = q.isEmpty() || tile->labelText().contains(q, Qt::CaseInsensitive);
                tile->setVisible(match);
                if (match) visibleTiles.push_back(tile);
            }
            for (int i = 0; i < visibleTiles.size(); ++i) {
                gb.grid->addWidget(visibleTiles[i], i / 2, i % 2);
            }
            const bool anyVis = !visibleTiles.isEmpty();
            gb.header->setVisible(anyVis);
            gb.gridHost->setVisible(anyVis);
        }
    });

    workspaceRow->addWidget(paletteFrame);

    auto* canvasCol = new QVBoxLayout;
    canvasCol->setContentsMargins(0, 0, 0, 0);
    canvasCol->setSpacing(6);

    // 端口选择与连线动态引导横幅
    m_impl->pickBanner = new QFrame(content);
    m_impl->pickBanner->setObjectName(QStringLiteral("schematicPickBanner"));
    m_impl->pickBanner->setStyleSheet(QStringLiteral(
        "QFrame#schematicPickBanner { background-color:%1; border:1px solid %2; border-radius:%3px; }")
        .arg(MxFunctions::UiPalette::selectedHex(), MxFunctions::UiPalette::primaryHex())
        .arg(radiusPx));
    auto* bannerRow = new QHBoxLayout(m_impl->pickBanner);
    bannerRow->setContentsMargins(10, 5, 10, 5);
    bannerRow->setSpacing(8);
    m_impl->pickBannerLabel = new QLabel(m_impl->pickBanner);
    m_impl->pickBannerLabel->setObjectName(QStringLiteral("schematicPickBannerLabel"));
    m_impl->pickBannerLabel->setProperty("mxLblNoTheme", true);
    m_impl->pickBannerLabel->setFont(sectionFont);
    m_impl->pickBannerLabel->setStyleSheet(QStringLiteral(
        "QLabel { font-family:'%1'; font-size:%2px; font-weight:bold; color:%3; background:transparent; border:none; }")
        .arg(fontFam).arg(bodyFontPx).arg(MxFunctions::UiPalette::primaryHex()));
    m_impl->pickBannerLabel->setWordWrap(true);
    m_impl->cancelPickBtn = new QPushButton(tr("取消选择"), m_impl->pickBanner);
    m_impl->cancelPickBtn->setObjectName(QStringLiteral("schemCancelPickButton"));
    m_impl->cancelPickBtn->setProperty("mxBtnNoTheme", true);
    m_impl->cancelPickBtn->setFont(btnFont);
    m_impl->cancelPickBtn->setCursor(Qt::PointingHandCursor);
    m_impl->cancelPickBtn->setFixedHeight(26);
    m_impl->cancelPickBtn->setStyleSheet(QStringLiteral(
        "QPushButton { font-family:'%1'; font-size:%2px; padding:0px 10px; color:%3; background:%4; border:1px solid %5; border-radius:%6px; }"
        "QPushButton:hover { border-color:%7; }")
        .arg(fontFam).arg(btnFontPx)
        .arg(MxFunctions::UiPalette::textHex(), MxFunctions::UiPalette::surfaceHex(), MxFunctions::UiPalette::borderHex())
        .arg(radiusPx).arg(MxFunctions::UiPalette::primaryHex()));
    connect(m_impl->cancelPickBtn, &QPushButton::clicked, this, [this] {
        if (m_impl->activePick.target != PickTarget::None) {
            cancelPortPick(true);
        } else if (m_impl->hasPendingPin) {
            m_impl->hasPendingPin = false;
            m_impl->updateBannerAndVisualStates();
            m_impl->statusLabel->setText(tr("已取消端口连线。"));
        }
    });
    bannerRow->addWidget(m_impl->pickBannerLabel, 1);
    bannerRow->addWidget(m_impl->cancelPickBtn);
    m_impl->pickBanner->hide();
    canvasCol->addWidget(m_impl->pickBanner);

    m_impl->scene = new QGraphicsScene(content);
    m_impl->scene->setFont(bodyFont);
    m_impl->view = new SchematicView(m_impl->scene, content);
    m_impl->view->setObjectName(QStringLiteral("multiphysicsSchematicView"));
    m_impl->view->setFont(bodyFont);
    m_impl->view->setFrameShape(QFrame::StyledPanel);
    m_impl->view->setStyleSheet(QStringLiteral(
        "QGraphicsView#multiphysicsSchematicView { border:1px solid %1; border-radius:%2px; }")
        .arg(MxFunctions::UiPalette::borderHex())
        .arg(radiusPx));
    m_impl->view->onSceneMouseMove = [this](const QPointF& scenePos) {
        if (m_impl->hasPendingPin || m_impl->activePick.target != PickTarget::None)
            m_impl->updateRubberBand(scenePos);
    };
    m_impl->view->onRightClickCancel = [this] {
        if (m_impl->activePick.target != PickTarget::None) {
            cancelPortPick(true);
            return true;
        }
        if (m_impl->hasPendingPin) {
            m_impl->hasPendingPin = false;
            m_impl->updateBannerAndVisualStates();
            m_impl->statusLabel->setText(tr("已取消端口连线。"));
            return true;
        }
        return false;
    };
    m_impl->view->onPreviewDropSpot = [this](const QString& col, const QString& subType, const QPointF& rawScenePos) {
        QJsonObject probe;
        if (col == "hydraulicNodes") probe.insert("nodeType", subType.isEmpty() ? QStringLiteral("Chamber") : subType);
        else if (col == "hydraulicComponents") probe.insert("componentType", subType);
        return m_impl->findNonOverlappingSpot(col, probe, rawScenePos);
    };
    m_impl->view->onItemDropped = [this](const QString& col, const QString& subType, const QPointF& rawScenePos) {
        m_impl->createAndPlaceEntity(col, subType, rawScenePos, false);
        raise();
    };
    canvasCol->addWidget(m_impl->view, 1);

    workspaceRow->addLayout(canvasCol, 1);
    rootLayout->addLayout(workspaceRow, 1);

    connect(fitBtn, &QPushButton::clicked, this, [this] {
        m_impl->fitSceneComfortably();
    });
    connect(zoomInBtn, &QPushButton::clicked, this, [this] {
        if (m_impl->view->transform().m11() < 3.5) m_impl->view->scale(1.18, 1.18);
    });
    connect(zoomOutBtn, &QPushButton::clicked, this, [this] {
        if (m_impl->view->transform().m11() > 0.25) m_impl->view->scale(1.0 / 1.18, 1.0 / 1.18);
    });
    connect(resetZoomBtn, &QPushButton::clicked, this, [this] {
        m_impl->view->resetTransform();
        if (!m_impl->blockItems.empty()) m_impl->view->centerOn(m_impl->scene->itemsBoundingRect().center());
    });

    const QString infoLabelQss = QStringLiteral(
        "QLabel { font-family:'%1'; font-size:%2px; font-weight:normal; color:%3; background:transparent; border:none; }")
        .arg(fontFam)
        .arg(bodyFontPx)
        .arg(MxFunctions::UiPalette::textHex());

    auto* scrubWidget = new QWidget(content);
    scrubWidget->setObjectName(QStringLiteral("schemScrubRow"));
    auto* scrubRow = new QHBoxLayout(scrubWidget);
    scrubRow->setContentsMargins(0, 0, 0, 0);
    scrubRow->setSpacing(8);
    auto* scrubTitle = makeSectionTag(tr("结果帧动态监测:"), scrubWidget);
    m_impl->frameSlider = new QSlider(Qt::Horizontal, scrubWidget);
    m_impl->frameSlider->setObjectName(QStringLiteral("schemTimelineSlider"));
    m_impl->frameTimeLabel = new QLabel(scrubWidget);
    m_impl->frameTimeLabel->setProperty("mxLblNoTheme", true);
    m_impl->frameTimeLabel->setFont(bodyFont);
    m_impl->frameTimeLabel->setStyleSheet(infoLabelQss);
    scrubRow->addWidget(scrubTitle);
    scrubRow->addWidget(m_impl->frameSlider, 1);
    scrubRow->addWidget(m_impl->frameTimeLabel);
    rootLayout->addWidget(scrubWidget);
    const auto refreshScrubVisibility = [this, scrubWidget] {
        const bool hasFrames = m_impl->solvedResult && !m_impl->solvedResult->frames.empty();
        scrubWidget->setVisible(hasFrames);
        if (hasFrames) {
            const QSignalBlocker block(m_impl->frameSlider);
            m_impl->frameSlider->setRange(0, int(m_impl->solvedResult->frames.size()) - 1);
            m_impl->frameSlider->setValue(std::clamp(m_impl->frameIndex, 0, int(m_impl->solvedResult->frames.size()) - 1));
        }
    };
    refreshScrubVisibility();
    connect(m_impl->frameSlider, &QSlider::valueChanged, this, [this](int idx) {
        m_impl->frameIndex = idx;
        m_impl->updateTelemetryLabels();
        if (m_impl->callbacks.onFrameScrubbed) m_impl->callbacks.onFrameScrubbed(idx);
    });

    auto* bottomRow = new QHBoxLayout;
    bottomRow->setSpacing(12);
    m_impl->statusLabel = new QLabel(QString(), content);
    m_impl->statusLabel->setObjectName(QStringLiteral("schemStatusLabel"));
    m_impl->statusLabel->setProperty("mxLblNoTheme", true);
    m_impl->statusLabel->setFont(bodyFont);
    m_impl->statusLabel->setStyleSheet(infoLabelQss);
    m_impl->statusLabel->setWordWrap(true);
    if (m_impl->view)
        m_impl->view->setToolTip(tr("单击元件与模型树/参数栏双向联动；点击任意端口圆点即可引出连线。"));
    auto* closeBtn = new QPushButton(tr("关闭"), content);
    closeBtn->setObjectName(QStringLiteral("schemCloseButton"));
    closeBtn->setProperty("mxBtnNoTheme", true);
    closeBtn->setFont(btnFont);
    closeBtn->setCursor(Qt::PointingHandCursor);
    closeBtn->setMinimumSize(68, btnOuterH);
    closeBtn->setFixedHeight(btnOuterH);
    closeBtn->setStyleSheet(QStringLiteral(
        "QPushButton { font-family:'%1'; font-size:%2px; padding:0px 14px; color:%3; background-color:%4;"
        " border:1px solid %5; border-radius:%6px; }"
        "QPushButton:hover { background-color:%7; border-color:%8; }")
        .arg(fontFam).arg(btnFontPx)
        .arg(MxFunctions::UiPalette::textHex(), MxFunctions::UiPalette::surfaceHex(), MxFunctions::UiPalette::borderHex())
        .arg(radiusPx)
        .arg(MxFunctions::UiPalette::hoverHex(), MxFunctions::UiPalette::primaryHex()));
    connect(closeBtn, &QPushButton::clicked, this, &QDialog::close);
    bottomRow->addWidget(m_impl->statusLabel, 1);
    bottomRow->addWidget(closeBtn);
    rootLayout->addLayout(bottomRow);

    m_impl->rebuildScene(false);
    m_impl->updateTelemetryLabels();
}

void MultiphysicsSchematicDialog::syncDocument(const NativeMotionDocument& document,
                                               const RigidResult* solvedResult,
                                               int frameIndex)
{
    m_impl->doc = document;
    const auto newSet = m_impl->currentEnabledEntitySet();
    if (newSet != m_impl->verifiedEntitySet) {
        m_impl->initialLayoutChecked = false;
    }
    m_impl->solvedResult = solvedResult;
    m_impl->frameIndex = std::max(0, frameIndex);
    if (m_impl->callbacks.runDiagnostics) {
        m_impl->lastReport = m_impl->callbacks.runDiagnostics(m_impl->doc);
    }
    if (auto* scrubWidget = findChild<QWidget*>(QStringLiteral("schemScrubRow"))) {
        const bool hasFrames = solvedResult && !solvedResult->frames.empty();
        scrubWidget->setVisible(hasFrames);
        if (hasFrames && m_impl->frameSlider) {
            const QSignalBlocker block(m_impl->frameSlider);
            m_impl->frameSlider->setRange(0, int(solvedResult->frames.size()) - 1);
            m_impl->frameSlider->setValue(std::clamp(m_impl->frameIndex, 0, int(solvedResult->frames.size()) - 1));
        }
    }
    m_impl->rebuildScene(false);
    m_impl->updateTelemetryLabels();
}

void MultiphysicsSchematicDialog::syncSelection(const QString& collection, int id, bool centerInView)
{
    m_impl->selectedCollection = collection;
    m_impl->selectedId = id;
    m_impl->updateBannerAndVisualStates();

    if (!centerInView || !m_impl->view || collection.isEmpty()) return;
    if (id >= 0) {
        const BlockKey k{collection, id};
        auto it = m_impl->blockItems.find(k);
        if (it != m_impl->blockItems.end() && it->second) {
            m_impl->view->ensureVisible(it->second, 90, 70);
            const auto row = m_impl->doc.entity(collection, id);
            if (!row.isEmpty() && m_impl->statusLabel && m_impl->activePick.target == PickTarget::None && !m_impl->hasPendingPin) {
                m_impl->statusLabel->setText(tr("当前选中：%1").arg(formatEntityBrief(collection, row)));
            }
        }
    } else {
        QRectF groupBounds;
        int count = 0;
        for (const auto& [bk, item] : m_impl->blockItems) {
            if (bk.collection != collection) continue;
            const QRectF r = item->mapToScene(item->boundingRect()).boundingRect();
            groupBounds = count == 0 ? r : groupBounds.united(r);
            ++count;
        }
        if (count > 0) {
            m_impl->view->ensureVisible(groupBounds.adjusted(-60, -50, 60, 50), 40, 40);
            if (m_impl->statusLabel && m_impl->activePick.target == PickTarget::None && !m_impl->hasPendingPin) {
                m_impl->statusLabel->setText(tr("已在原理图中高亮当前分类共 %1 个元件。").arg(count));
            }
        }
    }
}

void MultiphysicsSchematicDialog::setPlaybackFrame(int frameIndex)
{
    if (!m_impl->solvedResult || m_impl->solvedResult->frames.empty()) return;
    m_impl->frameIndex = std::clamp(frameIndex, 0, int(m_impl->solvedResult->frames.size()) - 1);
    if (m_impl->frameSlider) {
        const QSignalBlocker block(m_impl->frameSlider);
        m_impl->frameSlider->setValue(m_impl->frameIndex);
    }
    m_impl->updateTelemetryLabels();
}

void MultiphysicsSchematicDialog::beginPortPick(PickRequest request)
{
    if (m_impl->activePick.target != PickTarget::None && m_impl->activePick.onCancelled) {
        auto prevCancel = std::move(m_impl->activePick.onCancelled);
        m_impl->activePick = {};
        prevCancel();
    }
    m_impl->hasPendingPin = false;
    m_impl->activePick = std::move(request);
    if (!m_impl->activePick.ownerCollection.isEmpty() && m_impl->activePick.ownerId >= 0) {
        m_impl->selectedCollection = m_impl->activePick.ownerCollection;
        m_impl->selectedId = m_impl->activePick.ownerId;
    }
    m_impl->updateBannerAndVisualStates();
}

void MultiphysicsSchematicDialog::cancelPortPick(bool notifyCancelled)
{
    if (m_impl->activePick.target == PickTarget::None) return;
    auto cancelCb = std::move(m_impl->activePick.onCancelled);
    m_impl->activePick = {};
    m_impl->updateBannerAndVisualStates();
    if (notifyCancelled && cancelCb) cancelCb();
    if (m_impl->statusLabel) m_impl->statusLabel->setText(tr("已退出端口/节点图上拾取模式。"));
}

bool MultiphysicsSchematicDialog::isPortPicking() const
{
    return m_impl->activePick.target != PickTarget::None;
}

QString MultiphysicsSchematicDialog::selectedCollection() const
{
    return m_impl->selectedCollection;
}

int MultiphysicsSchematicDialog::selectedEntityId() const
{
    return m_impl->selectedId;
}

bool MultiphysicsSchematicDialog::activateEntityOrPin(const QString& collection, int id, const QString& pinKey)
{
    const BlockKey key{collection, id};
    if (!m_impl->blockItems.count(key)) return false;
    if (!pinKey.isEmpty()) return m_impl->handlePinClick(key, pinKey);
    m_impl->handleBlockClicked(key);
    return true;
}

void MultiphysicsSchematicDialog::showEvent(QShowEvent* event)
{
    MechMainWindow::mFramelessDialog::showEvent(event);
    if (!m_impl->initialFitDone) {
        m_impl->initialFitDone = true;
        if (layout()) layout()->activate();
        m_impl->fitSceneComfortably();
        QTimer::singleShot(0, this, [this] {
            if (isVisible()) m_impl->fitSceneComfortably();
        });
    }
}

void MultiphysicsSchematicDialog::keyPressEvent(QKeyEvent* event)
{
    if (event->key() == Qt::Key_Escape) {
        if (m_impl->activePick.target != PickTarget::None) {
            cancelPortPick(true);
            event->accept();
            return;
        }
        if (m_impl->hasPendingPin) {
            m_impl->hasPendingPin = false;
            m_impl->updateBannerAndVisualStates();
            event->accept();
            return;
        }
    }
    MechMainWindow::mFramelessDialog::keyPressEvent(event);
}

MultiphysicsSchematicDialog::~MultiphysicsSchematicDialog()
{
    cancelPortPick(true);
}

const NativeMotionDocument& MultiphysicsSchematicDialog::currentDocument() const
{
    return m_impl->doc;
}

bool MultiphysicsSchematicDialog::exportPng(const QString& filePath) const
{
    const bool hadBand = m_impl->rubberBandItem && m_impl->rubberBandItem->isVisible();
    if (m_impl->rubberBandItem) m_impl->rubberBandItem->setVisible(false);
    const QRectF bounds = m_impl->scene->itemsBoundingRect().adjusted(-40, -40, 40, 40);
    const QSize imgSize(std::max(640, int(std::ceil(bounds.width() * 1.5))),
                        std::max(400, int(std::ceil(bounds.height() * 1.5))));
    QImage image(imgSize, QImage::Format_ARGB32_Premultiplied);
    image.fill(QColor(248, 250, 252));
    QPainter painter(&image);
    painter.setRenderHints(QPainter::Antialiasing | QPainter::TextAntialiasing);
    m_impl->scene->render(&painter, QRectF(QPointF(0, 0), QSizeF(imgSize)), bounds);
    painter.end();
    if (m_impl->rubberBandItem) m_impl->rubberBandItem->setVisible(hadBand);
    return image.save(filePath);
}

} // namespace MotionOcc
