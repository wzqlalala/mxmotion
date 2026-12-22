#pragma execution_character_set("utf-8")
#include "NativeAircraftStruts.h"
#include "NativeMotionRuntime.h"
#include "TrialAircraftSystems.h"
#include <QSet>
#include <cmath>
#include <stdexcept>

namespace MotionOcc {
namespace {
using MxMotionExt::Trial::Air::Plan;
namespace Fleet=MxMotionExt::Trial::Fleet;
std::string mountKey(int id) {return "mount_"+std::to_string(id);}
void require(const QString& message) {
    if(!message.isEmpty())throw std::invalid_argument(message.toStdString());
}
motion::ExtensionComponentSpec definition(const NativeMotionDocument& doc,const QJsonObject& row) {
    require(aircraftMountIssue(doc,row));
    Plan saved;
    QString error;
    if(!Plan::read(row.value("settings").toObject(),saved,error,row.contains("characteristic")))require(error);
    const auto& p=saved.p;
    motion::ExtensionComponentSpec spec;
    spec.id=mountKey(row.value("id").toInt(-1));
    spec.type="AIRCRAFT_OLEO";
    spec.markers={"UM_"+std::to_string(row.value("top").toInt()),"UM_"+std::to_string(row.value("bottom").toInt())};
    spec.string_params["unit_system"]="mm-kg-s";
    // 两标记点的工程长度为 mm，力为 mN，压强为 mN/mm²，质量密度为 kg/mm³。
    spec.scalar_params={{"free_length",row.value("length_mm").toDouble()},
        {"side_load",row.value("side_N").toDouble()*1000},{"precharge",p.precharge_Pa*.001},
        {"gas_volume",p.gasVolume_m3*1e9},{"piston_area",p.piston_m2*1e6},
        {"stroke_limit",p.maxStroke_m*1000},{"oil_density",p.oil_kg_m3*1e-9},
        {"compression_cd",p.cdIn},{"rebound_cd",p.cdOut},{"dynamic_exponent",p.fastExponent},
        {"transition_speed",p.transition_m_s*1000},{"bearing_mu",p.bearingMu},
        {"bearing_spacing",p.bearingGap_m*1000},{"overhang",p.overhang_m*1000},
        {"seal_mu",p.sealMu},{"stop_stiffness",p.stop_N_m},{"stop_damping",p.stop_Ns_m}};
    spec.table_params["orifice_areas"]={p.hole0_m2*1e6,p.hole25_m2*1e6,p.hole50_m2*1e6,
                                          p.hole75_m2*1e6,p.hole100_m2*1e6};
    if(row.contains("characteristic")) {
        Fleet::sys::Oleo o;
        if(!Fleet::readOleo(row.value("characteristic").toObject(),p,o,error))require(error);
        spec.string_params["detail"]="yes";
        spec.string_params["gas_law"]=o.gas==Fleet::sys::Gas::Dual?"dual":
            o.gas==Fleet::sys::Gas::Measured?"measured":"single";
        spec.scalar_params["second_pressure"]=o.second_Pa*.001;
        spec.scalar_params["second_volume"]=o.secondVolume_m3*1e9;
        spec.scalar_params["relief_pressure"]=o.relief_Pa*.001;
        spec.scalar_params["relief_span"]=o.reliefSpan_Pa*.001;
        spec.scalar_params["relief_area"]=o.reliefArea_m2*1e6;
        spec.scalar_params["relief_cd"]=o.reliefCd;
        for(const auto& knot:o.spring_N) {
            spec.table_params["spring_curve"].push_back(knot.stroke_m*1000);
            spec.table_params["spring_curve"].push_back(knot.value*1000);
        }
        for(const auto& knot:o.hole_m2) {
            spec.table_params["meter_curve"].push_back(knot.stroke_m*1000);
            spec.table_params["meter_curve"].push_back(knot.value*1e6);
        }
    }
    return spec;
}
}  // namespace
QString aircraftMountIssue(const NativeMotionDocument& doc,const QJsonObject& row) {
    if(row.value("id").toInt(-1)<0 || row.value("name").toString().trimmed().isEmpty())
        return "请填写支柱名称。";
    const auto first=doc.entity("markers",row.value("top").toInt(-1));
    const auto second=doc.entity("markers",row.value("bottom").toInt(-1));
    if(first.isEmpty()||second.isEmpty())return "支柱安装点缺失，请重新指定上、下安装点。";
    const int i=first.value("bodyId").toInt(-1),j=second.value("bodyId").toInt(-1);
    if(i==j)return "上、下安装点应位于两个不同的刚体上。";
    for(int target:{i,j}) {
        const auto body=doc.entity("bodies",target);
        if(body.isEmpty()||!body.value("enabled").toBool(true))return "支柱引用的刚体已删除或停用。";
        for(const auto& v:doc.collection("autoFlexes")) {
            auto flex=v.toObject();
            if(flex.value("bodyId").toInt(-1)==target&&flex.value("enabled").toBool(true))
                return "此安装点所在构件已柔性化，请改用刚性构件上的标记点。";
        }
    }
    Plan saved;QString issue;
    if(!Plan::read(row.value("settings").toObject(),saved,issue,row.contains("characteristic")))return issue;
    if(row.contains("characteristic")) {
        Fleet::sys::Oleo o;
        if(!Fleet::readOleo(row.value("characteristic").toObject(),saved.p,o,issue))return issue;
    } else if(auto e=motion::aircraft::validate(motion::aircraft::Study::Drop,saved.p))
        return QString::fromStdString(e.message);
    if(saved.p.autoCharge)return "安装前请在油气支柱中直接给定初充绝压并应用。";
    const double len=row.value("length_mm").toDouble(),side=row.value("side_N").toDouble(-1);
    if(!std::isfinite(len)||len<=saved.p.maxStroke_m*1000)return "全伸长度应大于额定行程。";
    if(!std::isfinite(side)||side<0)return "轴承横向载荷应为非负力值。";
    return {};
}

void prepareAircraftStruts(NativeMotionSystem& system,const NativeMotionDocument& doc) {
    const auto data=doc.root.value("aircraftStruts");
    if(data.isUndefined())return;
    if(!data.isArray())throw std::invalid_argument("油气支柱安装信息格式无效。");
    QSet<QPair<int,int>> pairs;
    for(const auto& v:data.toArray()) {
        const auto row=v.toObject();
        auto spec=definition(doc,row);
        const int i=row.value("top").toInt(),j=row.value("bottom").toInt();
        auto pair=qMakePair(std::min(i,j),std::max(i,j));
        if(pairs.contains(pair)||!system.extensions_map.emplace(spec.id,spec).second)
            throw std::invalid_argument("油气支柱重复，请检查名称和两端安装点。");
        pairs.insert(pair);
    }
}
QVector<AircraftChannel> aircraftStrutChannels(const NativeMotionSystem& system,const NativeMotionDocument& doc) {
    QVector<AircraftChannel> output;
    for(const auto& v:doc.root.value("aircraftStruts").toArray()) {
        const int id=v.toObject().value("id").toInt(-1);
        const auto get=[&](const char* key,const char* source,const char* name,const char* unit,double factor){
            const auto* h=system.FindChannelResult("Aircraft."+mountKey(id)+"."+key);
            if(!h||h->unit!=source)throw std::runtime_error("油气支柱结果缺失或单位异常，未写入不完整通道。");
            output.push_back({id,QString::fromUtf8(name),unit,h,factor});
        };
        get("stroke_mm","mm","压缩行程","mm",1);
        get("force_mN","mN","支柱轴力","N",.001);
        get("pressure_kPa","kPa","气室绝压","MPa",.001);
        if(v.toObject().contains("characteristic")) {
            get("gas_mN","mN","气弹簧","N",.001);
            get("hydraulic_mN","mN","节流阻尼","N",.001);
            get("friction_mN","mN","轴承与密封摩擦","N",.001);
            get("stop_mN","mN","行程止挡","N",.001);
            get("diff_kPa","kPa","节流压差","MPa",.001);
            get("relief","1","卸压阀开度","1",1);
            get("stage","1","高压室参与","1",1);
            get("loss_uW","uW","耗散功率","W",1e-6);
        }
    }
    return output;
}
}  // namespace MotionOcc
