#pragma execution_character_set("utf-8")
#include "MotionCableScene.h"
#include "MotionModalScene.h"
#include "NativeCableBend.h"
#include "NativeMotionCables.h"
#include "mxr/view/CCSMRendWidget.h"
#include "mxr/label/SymbolDescription.h"
#include "mxr/label/mSymbolController.h"

#include <QMap>
#include <QSet>
#include <algorithm>
#include <cmath>
#include <vector>

namespace MxMotionExt::CableScene {
namespace {
using View = mxr::CCSMRendWidget;
using Vec = QVector3D;
using Vector = motion::MotionVector<>;
const QString cacheName = QStringLiteral("mxMotionCableGraphics");
const QString bendPoint = QStringLiteral("mxMotionBendViolation");
const QString stationPoint = QStringLiteral("mxCableSelectedStation");
const QString activeHandle="mxCableActiveHandle",routeWarning="mxCableClearanceViolation";
const QString edgeI="mxCableEdgeStart",edgeJ="mxCableEdgeEnd",edgeVia="mxCableEdgeVia";
const QStringList groups{"flexibleCables","pulleyCables","tensionCables"};

struct Shape {
    QString group;
    QJsonObject definition;
    ModalScene::SurfacePtr modal{};
    bool operator==(const Shape& other) const {
        return group == other.group && definition == other.definition && modal == other.modal;
    }
};
using Shapes = QMap<QString,Shape>;
QString key(const QString& group,const QJsonObject& row) {
    return QStringLiteral("mxCable_%1_%2").arg(group).arg(row.value("id").toInt(-1));
}

Vector point(const QJsonValue& value) {
    const auto p=value.toObject();
    return {p.value("x").toDouble(),p.value("y").toDouble(),p.value("z").toDouble()};
}
Vec asVec(const Vector& p) {return Vec(float(p.x()),float(p.y()),float(p.z()));}

template<class Indices>
bool surface(View* view,const QString& id,const QVector<Vec>& nodes,const Indices& tris,
             const Vec& base,const QVector<double>* values=nullptr,double lo=0.,double hi=0.,
             const unsigned char* table=nullptr,int count=0) {
    auto* ctrl=view->GetSymbolController();
    if (!ctrl || nodes.size()<3 || tris.size()<3 || tris.size()%3) return false;
    for (const auto i:tris) if (i<0 || i>=nodes.size()) return false;
    auto* s=ctrl->getOrCreateSymbolData<mxr::UniversalSymbolFont>(id);
    s->_lineIndex.clear();
    s->_pointIndex_size.clear();
    s->_faceDepthState=true;
    s->_faceIsFixedPixel=false;
    s->_showState=true;
    s->_vexter=nodes;
    auto& faces=s->_faceIndex;
    faces.assign(tris.begin(),tris.end());
    auto& colors=s->_faceColorArray;
    colors.clear();
    colors.reserve(nodes.size());
    if (values && values->size()==nodes.size() && table && count>=2) {
        // 物理场逐顶点映射，不用光照改变图例颜色。
        const auto color=[&](int j) {return Vec(table[3*j],table[3*j+1],table[3*j+2]);};
        for (const double value:*values) {
            const double f=hi>lo && std::isfinite(value)?std::clamp((value-lo)/(hi-lo),0.,1.):0.;
            const double t=f*(count-1);
            const int j=std::min(count-2,int(t));
            colors.append(color(j)*float(j+1-t)+color(j+1)*float(t-j));
        }
    } else {
        // 实体预览按三角形着色，矩形截面的棱线两侧保留独立法向。
        static const Vec light=Vec(-.28f,-.48f,.83f).normalized();
        s->_vexter.clear();
        s->_vexter.reserve(int(tris.size()));
        colors.reserve(int(tris.size()));
        for (int i=0;i<int(tris.size());i+=3) {
            const auto normal=Vec::normal(nodes[tris[i]],nodes[tris[i+1]],nodes[tris[i+2]]);
            const float f=std::clamp(Vec::dotProduct(normal,light),-1.f,1.f);
            const auto tone=base*(.8f+.195f*f)+Vec(12,16,17)*std::pow(std::max(0.f,f),16.f);
            for (int k=i;k<i+3;++k) {
                s->_vexter.append(nodes[tris[k]]);
                colors.append(tone);
                faces[k]=unsigned(k);
            }
        }
    }
    ctrl->createSymbol(s);
    return true;
}

Shape resolved(const QString& group,QJsonObject row,const QJsonObject& data) {
    if (group=="tensionCables") {
        for (const auto& end:{QStringLiteral("I"),QStringLiteral("J")}) {
            const int id=row.value("marker"+end+"Id").toInt(-1);
            if (id<0) continue;
            for (const auto& raw:data.value("markers").toArray()) {
                const auto marker=raw.toObject();
                if (marker["id"].toInt(-1)==id) {
                    row["local"+end]=marker.value("localPosition");
                    row["body"+end+"Id"]=marker.value("bodyId");
                    break;
                }
            }
        }
    }
    return {group,row};
}

Shapes definitions(const QJsonObject& root) {
    Shapes result;
    const auto data=root.value("motionData").toObject();
    for (const auto& group:groups) {
        for (const auto& item:data.value(group).toArray()) {
            const auto row=item.toObject();
            if (row.value("id").toInt(-1)>=0 && row.value("enabled").toBool(true) && row.value("visible").toBool(true))
                result.insert(key(group,row),resolved(group,row,data));
        }
    }
    // 与线缆共用安装态和播放态的切换，模态网格不进入线缆编辑器。
    const auto files=root.value("modelMigration").toObject().value("modalFiles").toObject();
    if (!files.isEmpty()) for (const auto& item:data.value("importedMnfBodies").toArray()) {
        const auto row=item.toObject();
        const int id=row["id"].toInt(-1);
        if (id<0 || !row["enabled"].toBool(true) || !row["visible"].toBool(true)) continue;
        if (auto mesh=ModalScene::surface(files,row);mesh && !mesh->triangles.empty())
            result.insert("mxMnfInstalled_"+QString::number(id),{"importedMnfBodies",row,mesh});
    }
    return result;
}

bool initialSurface(const Shape& shape,MotionOcc::NativeCablePolylineSample& mesh,Vec& color) {
    const auto& row=shape.definition;
    if (!row.value("enabled").toBool(true) || !row.value("visible").toBool(true)) return false;
    if (shape.modal) {
        ModalScene::transform(*shape.modal,row,mesh.referenceNodes);
        mesh.surfaceTriangles=shape.modal->triangles;
        color=Vec(119,180,204);
        return !mesh.referenceNodes.empty();
    }
    color=Vec(47,137,132);
    if (shape.group=="flexibleCables") {
        if (!MotionOcc::buildCableSectionPreview(row,mesh)) return false;
        color=row.value("harnessBranch").toObject().isEmpty()?Vec(55,113,164):Vec(16,131,139);
    } else {
        std::vector<Vector> points;
        const bool pulley=shape.group=="pulleyCables";
        if (pulley) {
            MotionOcc::buildPulleyPreviewPolyline(row,points);
            color=Vec(107,117,144);
        } else {
            points={point(row.value("localI")),point(row.value("localJ"))};
            if ((points[1]-points[0]).Length2()<1.e-16) return false;
        }
        const double diameter=row.value("visualDiameter").toDouble(pulley?4.:2.6);
        if (!(diameter>0.) || points.size()<2) return false;
        MotionOcc::buildCablePreviewTubeMesh(points,.5*diameter,{},mesh,true);
    }
    return true;
}
void markers(View* view,const QString& id,const QVector<Vec>& positions,const Vec& color,float size) {
    if (positions.isEmpty()) return;
    auto* ctrl=view->GetSymbolController();
    auto* s=ctrl->getOrCreateSymbolData<mxr::UniversalSymbolFont>(id);
    s->_vexter=positions;
    s->_pointIndex_size.clear();
    for (int i=0;i<positions.size();++i) s->_pointIndex_size.push_back({unsigned(i),size});
    s->_pointDepthState=false;
    s->_pointColor=color;
    s->_showState=true;
    ctrl->createSymbol(s);
}

bool paintInitial(View* view,const QString& id,const Shape& shape,bool editing,
                  const MotionOcc::NativeCablePolylineSample* solved=nullptr,bool envelope=false) {
    MotionOcc::NativeCablePolylineSample installed;
    Vec color;
    if (!solved && !initialSurface(shape,installed,color)) return false;
    const auto& mesh=solved?*solved:installed;
    const auto& row=shape.definition;
    QVector<Vec> nodes;
    const auto& v=mesh.referenceNodes;
    nodes.reserve(int(v.size()/3));
    for (std::size_t i=0;i+2<v.size();i+=3)
        nodes.append(Vec(float(v[i]),float(v[i+1]),float(v[i+2])));
    const auto tone=envelope?Vec(37,151,165):editing?Vec(232,145,49):color;
    if (!surface(view,id,nodes,mesh.surfaceTriangles,tone)) return false;
    if (!solved && editing && shape.group=="flexibleCables" && row.value("minimumBendRadius").toDouble()>0.) {
        const auto bend=MotionOcc::initialCableBend(row);
        if (bend.violates(row.value("minimumBendRadius").toDouble())) {
            markers(view,bendPoint,{asVec(bend.point)},Vec(219,51,38),10.f);
        }
    }
    return true;
}

// 面板中的一个路径点对应视口中的一个标记。滑轮按实际轮轴和节圆绘制，导向孔只标点。
void drawStation(View* view,const Shape& shape,int index) {
    const bool pulley=shape.group=="pulleyCables";
    const auto& row=shape.definition;
    if (index<0 || !row.value("enabled").toBool(true) || !row.value("visible").toBool(true) ||
        (!pulley && (shape.group!="flexibleCables" || row.value("routeMode")!="Waypoints"))) return;
    const auto items=row.value(pulley?"pulleys":"waypoints").toArray();
    if (index>=items.size()) return;
    const auto anchor=items.at(index).toObject();
    const auto position=anchor.value(pulley?"center":"point");
    if (!position.isObject()) return;
    const auto center=asVec(point(position));
    auto* ctrl=view->GetSymbolController();
    auto* s=ctrl->getOrCreateSymbolData<mxr::UniversalSymbolFont>(stationPoint);
    s->_vexter={center};
    s->_pointIndex_size={{0u,9.f}};
    s->_pointColor=Vec(0,118,215);
    s->_pointDepthState=false;
    s->_lineDepthState=false;
    s->_lineIndex.clear();
    s->_lineIsFixedPixel=false;
    s->_lineColor=Vec(0,118,215);
    s->_enableLineWidth=true;
    s->_lineWidth=2.f;
    const auto axis=asVec(point(anchor.value("axis"))).normalized();
    const float radius=float(anchor.value("radius").toDouble(10.));
    if (pulley && radius>0.f && !axis.isNull()) {
        const Vec u=Vec::crossProduct(axis,std::abs(axis.x())<.8f?Vec(1,0,0):Vec(0,1,0)).normalized();
        const Vec v=Vec::crossProduct(axis,u);
        constexpr unsigned n=72;
        for (unsigned j=0;j<n;++j) {
            const double angle=6.283185307179586*double(j)/n;
            s->_vexter.append(center+radius*(u*float(std::cos(angle))+v*float(std::sin(angle))));
            s->_lineIndex.insert(s->_lineIndex.end(),{j+1,(j+1)%n+1});
        }
    }
    s->_showState=true;
    ctrl->createSymbol(s);
}

class Scene final:public QObject {
public:
    explicit Scene(View* v):QObject(v),view(v) {setObjectName(cacheName);}
    View* view;
    Shapes saved,shown;
    QString selected;
    int station=-1;
    QSet<QString> playback;
    bool playing=false;

    void erase(const QString& name) {
        auto* ctrl=view->GetSymbolController();
        if (ctrl && ctrl->isExistSymbol(name)) ctrl->deleteSymbol({name});
    }
    bool hasDraft=false;
    void eraseDraft() {
        if (!hasDraft) return;
        erase(edgeI);erase(edgeJ);erase(edgeVia);erase(activeHandle);erase(routeWarning);
        hasDraft=false;
    }
    void update() {
        if (auto* ctrl=view->GetSymbolController()) ctrl->UpdateAllSymbol();
        view->updatePaint();
    }
    void redraw(const QString& editId={}) {
        if (playing) return;
        auto* ctrl=view->GetSymbolController();
        if (!ctrl) return;
        const bool changed=editId!=selected;
        if (changed) {station=-1;eraseDraft();}
        if (changed || !editId.isEmpty()) erase(stationPoint);
        if (changed || !editId.isEmpty()) erase(bendPoint);
        for (const auto& id:shown.keys()) {
            if (!saved.contains(id)) {erase(id);shown.remove(id);}
        }
        std::vector<QString> visible;
        for (auto it=saved.constBegin();it!=saved.constEnd();++it) {
            const auto& id=it.key();
            if (id==editId || (changed && id==selected) || !ctrl->isExistSymbol(id) ||
                !shown.contains(id) || !(shown[id]==it.value())) {
                erase(id);
                shown.remove(id);
                if (paintInitial(view,id,it.value(),id==editId)) shown.insert(id,it.value());
            } else visible.push_back(id);
        }
        selected=editId;
        if (station>=0 && saved.contains(selected)) drawStation(view,saved[selected],station);
        if (!visible.empty()) ctrl->setSymbolShowState(visible,true);
        update();
    }
};
Scene* scene(View* view,bool create) {
    if (!view || !view->GetSymbolController()) return nullptr;
    auto* s=static_cast<Scene*>(view->findChild<QObject*>(cacheName,Qt::FindDirectChildrenOnly));
    return !s && create ? new Scene(view) : s;
}
} // namespace

bool accepts(const QString& group) {return groups.contains(group);}

QVector<Vec> installedPoints(const QJsonObject& root) {
    QVector<Vec> points;
    const auto items=definitions(root);
    for (const auto& shape:items) {
        MotionOcc::NativeCablePolylineSample mesh;
        Vec color;
        if (!initialSurface(shape,mesh,color)) continue;
        const auto& v=mesh.referenceNodes;
        for (std::size_t i=0;i+2<v.size();i+=3)
            points.append(Vec(float(v[i]),float(v[i+1]),float(v[i+2])));
    }
    return points;
}
void refresh(View* view,const QJsonObject& root) {
    const auto next=definitions(root);
    if (auto* s=scene(view,!next.isEmpty())) {
        s->saved=next;
        s->redraw(next.contains(s->selected)?s->selected:QString());
    }
}
void edit(View* view,const QString& group,const QJsonObject& row,const QJsonObject& data) {
    if (!accepts(group)) {endEdit(view);return;}
    if (auto* s=scene(view,true)) {
        const auto id=key(group,row);
        s->saved.insert(id,resolved(group,row,data));
        s->redraw(id);
    }
}
void focusStation(View* view,const QString& group,int id,int index) {
    auto* s=scene(view,false);
    if (!s || s->playing || s->selected!=key(group,{{"id",id}}) || s->station==index) return;
    s->station=index;
    s->erase(stationPoint);
    if (index>=0 && s->saved.contains(s->selected)) drawStation(view,s->saved[s->selected],index);
    s->update();
}
bool canPreviewEdge(View* view,int id) {
    const auto* s=scene(view,false);
    return s && !s->playing && s->selected==key("flexibleCables",{{"id",id}});
}
void previewEdge(View* view,int id,const QVector<Vec>& points) {
    if (!canPreviewEdge(view,id)) return;
    auto* s=scene(view,false);
    s->eraseDraft();
    if (points.size()==1 && view->GetSymbolController()) {
        markers(view,edgeVia,points,Vec(0,158,172),7.f);
        s->hasDraft=true;
    } else if (points.size()>=3 && view->GetSymbolController()) {
        markers(view,edgeVia,points.mid(1,points.size()-2),Vec(232,145,49),7.f);
        markers(view,edgeI,{points.first()},Vec(232,55,53),10.f);
        markers(view,edgeJ,{points.last()},Vec(43,107,219),10.f);
        s->hasDraft=true;
    }
    s->update();
}
void previewRoute(View* view,int id,const QJsonObject& draft,const QVector<Vec>& handles,int active,const QVector<Vec>& warning,
                  const MotionOcc::NativeCablePolylineSample* solved,bool envelope) {
    if (!canPreviewEdge(view,id)) return;
    auto* s=scene(view,false);
    s->eraseDraft();
    if (draft.isEmpty()) {
        s->redraw(s->selected);
        return;
    }
    if (!view->GetSymbolController()) return;
    // 仅替换当前对象的临时图元。saved 始终指向工程，撤销、离开面板时可重建。
    s->erase(s->selected);
    s->shown.remove(s->selected);
    s->erase(stationPoint);
    s->erase(bendPoint);
    paintInitial(view,s->selected,Shape{"flexibleCables",draft},true,solved,envelope);
    if (handles.size()>=2) {
        QVector<Vec> via;
        for (int i=1;i+1<handles.size();++i) if (i!=active) via.append(handles[i]);
        if (!via.isEmpty()) markers(view,edgeVia,via,Vec(47,92,157),12.f);
        if (active!=0) markers(view,edgeI,{handles.first()},Vec(232,55,53),10.f);
        if (active!=handles.size()-1) markers(view,edgeJ,{handles.last()},Vec(43,107,219),10.f);
        if (active>=0 && active<handles.size())
            markers(view,activeHandle,{handles[active]},Vec(0,158,172),15.f);
    }
    if (!warning.isEmpty()) markers(view,routeWarning,warning,Vec(219,51,38),11.f);
    s->hasDraft=true;
    s->update();
}
void endEdit(View* view) {
    if (auto* s=scene(view,false);s && !s->selected.isEmpty()) s->redraw();
}
void paintFrame(View* view,const QVector<FrameSurface>& frame,const unsigned char* rgb,int colors,const FrameMarks& marks) {
    auto* s=scene(view,!frame.isEmpty());
    if (!s) return;
    if (!s->playing) {
        s->playing=true;
        s->eraseDraft();
        for (const auto& id:s->shown.keys()) s->erase(id);
        s->shown.clear();
        s->erase(bendPoint);
        s->erase(stationPoint);
    }
    QSet<QString> next;
    for (const auto& item:frame) {
        if (!item.nodes || !item.triangles) continue;
        const auto id=QStringLiteral("mxCableFrame_%1").arg(item.body);
        if (surface(view,id,*item.nodes,*item.triangles,Vec(191,201,211),item.values,
                    item.lower,item.upper,rgb,colors)) next.insert(id);
    }
    if (!marks.violations.isEmpty()) {
        markers(view,bendPoint,marks.violations,Vec(219,51,38),11.f);
        next.insert(bendPoint);
    }
    if (!marks.selected.isEmpty()) {
        const QString name="mxMotionBendFocus";
        markers(view,name,marks.selected,Vec(250,175,31),10.f);
        next.insert(name);
    }
    for (const auto& id:s->playback) if (!next.contains(id)) s->erase(id);
    if (!next.isEmpty() || !s->playback.isEmpty()) s->update();
    s->playback=next;
}
void endPlayback(View* view) {
    if (auto* s=scene(view,false);s && s->playing) {
        for (const auto& id:s->playback) s->erase(id);
        s->playing=false;
        s->playback.clear();
        s->redraw(s->selected);
    }
}
} // namespace MxMotionExt::CableScene
