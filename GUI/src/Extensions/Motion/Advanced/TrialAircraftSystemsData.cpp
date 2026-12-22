#pragma execution_character_set("utf-8")
#include "TrialAircraftSystems.h"
#include "NativePhysicalInput.h"
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QSaveFile>
#include <QRegularExpression>
#include <cmath>
#include <set>

namespace MxMotionExt::Trial::Fleet {
namespace {
bool reject(QString& error,const QString& why) {error=why;return false;}
bool readFile(const QString& path,QByteArray& data,QString& error) {
    QFile f(path);
    if(!f.open(QFile::ReadOnly))return reject(error,f.errorString());
    if(f.size()>4*1024*1024)return reject(error,"本文件超过四兆字节，请检查是否选择了正确的输入文件。");
    data=f.readAll();
    return f.error()==QFile::NoError || reject(error,f.errorString());
}
bool readObject(const QString& path,QJsonObject& out,QString& error) {
    QByteArray buf;if(!readFile(path,buf,error))return false;
    QJsonParseError status;
    auto doc=QJsonDocument::fromJson(buf,&status);
    if(status.error!=QJsonParseError::NoError || !doc.isObject())return reject(error,"文件内容有误，请选择有效的航空方案。");
    out=doc.object();return true;
}
QJsonArray point(const sys::Point& pt) {return {pt.x_m,pt.y_m,pt.z_m};}
sys::Point point(const QJsonValue& v) {
    const auto a=v.toArray();
    return {a.at(0).toDouble(),a.at(1).toDouble(),a.at(2).toDouble()};
}
QJsonObject legObject(const sys::Gear& g) {
    QJsonArray wheels;
    for(const auto& w:g.wheels) wheels.append(QJsonObject{{"name",text(w.name)},{"center_m",point(w.at)},
        {"radius_m",w.radius_m},{"mass_kg",w.mass_kg},{"inertia_kgm2",w.inertia_kgm2},
        {"grip",w.grip},{"brakeRatio",w.brakeRatio}});
    return {{"name",text(g.name)},{"socket",text(g.socket)},{"style",int(g.style)},{"wheels",wheels},
        {"length_m",g.length_m},{"areaRatio",g.areaRatio},{"mass_kg",g.mass_kg},{"arm_m",g.arm_m},
        {"lug_m",g.lug_m},{"cant_m",g.cant_m},{"pitchI_kgm2",g.pitchI_kgm2},{"pitchK_Nm_rad",g.pitchK_Nm_rad},
        {"pitchC_Nms_rad",g.pitchC_Nms_rad},{"steerRatio",g.steerRatio}};
}
sys::Gear legValue(const QJsonObject& v) {
    sys::Gear g;
    g.name=v["name"].toString().toStdString();g.socket=v["socket"].toString().toStdString();
    g.style=sys::Style(v["style"].toInt(-1));
    g.length_m=v["length_m"].toDouble();g.areaRatio=v["areaRatio"].toDouble();g.mass_kg=v["mass_kg"].toDouble();
    g.arm_m=v["arm_m"].toDouble();g.lug_m=v["lug_m"].toDouble();g.cant_m=v["cant_m"].toDouble();
    g.pitchI_kgm2=v["pitchI_kgm2"].toDouble();g.pitchK_Nm_rad=v["pitchK_Nm_rad"].toDouble();
    g.pitchC_Nms_rad=v["pitchC_Nms_rad"].toDouble();g.steerRatio=v["steerRatio"].toDouble();
    for(auto item:v["wheels"].toArray()) {
        auto w=item.toObject();
        g.wheels.push_back({w["name"].toString().toStdString(),point(w["center_m"]),w["radius_m"].toDouble(),
            w["mass_kg"].toDouble(),w["inertia_kgm2"].toDouble(),w["grip"].toDouble(),w["brakeRatio"].toDouble()});
    }
    return g;
}
QJsonArray tableObject(const std::vector<sys::Knot>& v) {
    QJsonArray a;
    for(const auto& x:v)a.append(QJsonArray{x.stroke_m,x.value});
    return a;
}
std::vector<sys::Knot> knots(const QJsonValue& a) {
    std::vector<sys::Knot> rows;
    for(auto v:a.toArray()) rows.push_back({v.toArray().at(0).toDouble(),v.toArray().at(1).toDouble()});
    return rows;
}
QString malformed(){return "文件存在缺失、多余或格式不符的字段，原数据已保留。";}
}  // namespace

bool writeFile(const QString& path,const QByteArray& data,QString& error) {
    QSaveFile f(path);
    if(!f.open(QFile::WriteOnly)||f.write(data)!=data.size()||!f.commit())return reject(error,f.errorString());
    error.clear();return true;
}
QJsonObject encodeOleo(const sys::Oleo& o) {
    return {{"gas",int(o.gas)},{"second_Pa",o.second_Pa},{"secondVolume_m3",o.secondVolume_m3},
        {"relief_Pa",o.relief_Pa},{"reliefArea_m2",o.reliefArea_m2},{"reliefSpan_Pa",o.reliefSpan_Pa},
        {"reliefCd",o.reliefCd},{"spring_N",tableObject(o.spring_N)},{"hole_m2",tableObject(o.hole_m2)}};
}
bool readOleo(const QJsonObject& v,const Air::Parameters& p,sys::Oleo& o,QString& error) {
    sys::Oleo next;
    next.gas=sys::Gas(v["gas"].toInt(-1));
    next.second_Pa=v["second_Pa"].toDouble();next.secondVolume_m3=v["secondVolume_m3"].toDouble();
    next.relief_Pa=v["relief_Pa"].toDouble();next.reliefArea_m2=v["reliefArea_m2"].toDouble();
    next.reliefSpan_Pa=v["reliefSpan_Pa"].toDouble();next.reliefCd=v["reliefCd"].toDouble();
    next.spring_N=knots(v["spring_N"]);next.hole_m2=knots(v["hole_m2"]);
    if(encodeOleo(next)!=v)return reject(error,malformed());
    if(auto e=sys::validateOleo(p,next))return reject(error,text(e.message));
    o=std::move(next);error.clear();return true;
}
QString gasTitle(sys::Gas n) {return QStringList{"单气室","双气室","实测气弹簧"}.value(int(n));}
QString styleTitle(sys::Style n) {return QStringList{"直柱式","摇臂式","三支杆式"}.value(int(n));}
QStringList labelsFor(const sys::Input& f) {
    if(f.key=="roadLane")return {"全宽","仅左侧","仅右侧"};
    if(f.key=="deckApproach")return {"预载与释放","下沉接地"};
    if(f.key=="antiSkid")return {"关闭","开启"};
    if(auto b=Air::field(f.key))return Air::choices(*b);
    return {};
}
QString folder(){
    QDir root(QCoreApplication::applicationDirPath());
    for(auto dir:{"../docs/examples/aircraft/systems","docs/examples/aircraft/systems"})
        if(QDir(root.filePath(dir)).exists())return QDir(root.filePath(dir)).canonicalPath();
    return Air::exampleDirectory();
}
bool saveGear(const QString& path,const sys::Gear& g,QString& error) {
    QJsonObject o{{"format","MxMotion.Gear"},{"version",1},{"gear",legObject(g)}};
    return writeFile(path,QJsonDocument(o).toJson(),error);
}
bool loadGear(const QString& path,sys::Gear& g,QString& error) {
    QJsonObject o;if(!readObject(path,o,error))return false;
    sys::Gear next=legValue(o["gear"].toObject());
    if(QJsonObject{{"format","MxMotion.Gear"},{"version",1},{"gear",legObject(next)}}!=o)
        return reject(error,"起落架模板格式无效。");
    auto trial=sys::example(sys::Test::Drop);
    trial.common.maxStroke_m=.01;
    trial.gears={next};trial.ports.front().name=next.socket;
    if(auto issue=sys::validateAssembly(trial))return reject(error,text(issue.message));
    g=std::move(next);return true;
}

QJsonObject Setup::encode() const {
    const auto& a=plane;
    QJsonObject values;
    for(const auto& d:sys::inputs()) if(!d.oleo)values[text(d.key)]=d.read(a);
    QJsonArray ports,legs,modes,commands,variations;
    for(const auto& v:a.ports)ports.append(QJsonObject{{"name",text(v.name)},{"point_m",point(v.at)}});
    for(const auto& v:a.gears)legs.append(legObject(v));
    for(const auto& v:a.modes) {
        QJsonObject shape;
        for(size_t i=0;i<a.ports.size() && i<v.shape.size();++i) shape[text(a.ports[i].name)]=v.shape[i];
        modes.append(QJsonObject{{"name",text(v.name)},{"mass_kg",v.mass_kg},{"frequency_Hz",v.frequency_Hz},
                                 {"damping",v.damping},{"shape",shape}});
    }
    for(const auto& v:a.commands) commands.append(QJsonObject{{"time_s",v.time_s},{"steer_rad",v.steer_rad},
        {"brake",v.brake},{"throttle",v.throttle},{"elevator_rad",v.elevator_rad},
        {"aileron_rad",v.aileron_rad},{"rudder_rad",v.rudder_rad}});
    for(const auto& v:axes) {
        QJsonArray points;
        for(double n:v.valuesSI)points.append(n);
        variations.append(QJsonObject{{"field",text(v.field)},{"valuesSI",points}});
    }
    return {{"format","MxMotion.AircraftSystem"},{"version",1},{"test",text(sys::key(a.test))},
            {"name",text(a.name)},{"valuesSI",values},{"strut",encodeOleo(a.strut)},{"ports",ports},
            {"gears",legs},{"commands",commands},{"modes",modes},{"variations",variations}};
}
bool Setup::read(const QJsonObject& o,Setup& dest,QString& error) {
    Setup next;
    auto& a=next.plane;
    a={};
    if(o["format"].toString()!="MxMotion.AircraftSystem" || o["version"].toInt()!=1 ||
       !sys::findTest(o["test"].toString().toStdString(),a.test))
        return reject(error,"航空装配文件的版本或试验类型不支持。");
    a.name=o["name"].toString().toStdString();
    auto values=o["valuesSI"].toObject();
    for(const auto& f:sys::inputs()) if(!f.oleo) {
        const auto v=values.value(text(f.key));
        if(!v.isDouble() || v.toDouble()<f.minSI || v.toDouble()>f.maxSI ||
           (f.choices && v.toDouble()!=std::floor(v.toDouble())))
            return reject(error,text(f.title)+" 缺失、格式错误或超出范围。");
        f.set(a,v.toDouble());
    }
    if(!readOleo(o["strut"].toObject(),a.common,a.strut,error))return false;
    if(o["ports"].toArray().size()>12 || o["gears"].toArray().size()>12 ||
       o["modes"].toArray().size()>12 || o["commands"].toArray().size()>4096)
        return reject(error,"安装口、轮架、振型或控制记录过多。");
    for(auto p:o["ports"].toArray())a.ports.push_back({p.toObject()["name"].toString().toStdString(),point(p.toObject()["point_m"])});
    for(auto g:o["gears"].toArray())a.gears.push_back(legValue(g.toObject()));
    for(auto q:o["modes"].toArray()) {
        auto v=q.toObject();
        sys::Mode m{v["name"].toString().toStdString(),v["mass_kg"].toDouble(),v["frequency_Hz"].toDouble(),
                    v["damping"].toDouble(),{}};
        for(const auto& port:a.ports)m.shape.push_back(v["shape"].toObject()[text(port.name)].toDouble());
        a.modes.push_back(std::move(m));
    }
    for(auto c:o["commands"].toArray()) {
        auto v=c.toObject();
        a.commands.push_back({v["time_s"].toDouble(),v["steer_rad"].toDouble(),v["brake"].toDouble(),
            v["throttle"].toDouble(),v["elevator_rad"].toDouble(),v["aileron_rad"].toDouble(),v["rudder_rad"].toDouble()});
    }
    std::set<std::string> seen;
    size_t count=1;
    for(auto axis:o["variations"].toArray()) {
        const auto k=axis.toObject()["field"].toString().toStdString();
        const auto f=sys::input(k);
        if(!f || !sys::active(*f,a) || f->choices || !seen.insert(k).second || seen.size()>2)
            return reject(error,"批算参数重复或不适用于此工况。");
        sys::Variation v;v.field=k;
        std::set<double> points;
        for(auto x:axis.toObject()["valuesSI"].toArray()) {
            if(!x.isDouble() || !points.insert(x.toDouble()).second)return reject(error,"批算取值重复或格式不正确。");
            v.valuesSI.push_back(x.toDouble());
        }
        count*=points.size();
        if(count>32 || count==0)return reject(error,"批算组合数量应在一至三十二个之间。");
        next.axes.push_back(std::move(v));
    }
    // 精确核对字段集合、数组形状和类型，避免读取高版本文件后丢失未知数据。
    if(next.encode()!=o)return reject(error,malformed());
    if(auto e=sys::validateAssembly(a))return reject(error,text(e.message));
    dest=std::move(next);error.clear();return true;
}
bool Setup::save(const QString& path,QString& error) const {
    Setup check;
    auto o=encode();
    return read(o,check,error) && writeFile(path,QJsonDocument(o).toJson(),error);
}
bool Setup::load(const QString& path,QString& error) {
    QJsonObject o;return readObject(path,o,error) && read(o,*this,error);
}
Air::Unit display(const std::string& key,const std::string& unit) {
    if(unit=="m^2" && key=="wing_m2")return {"m^2",1};
    if(unit=="m^3/s")return {"L/s",1000};
    if(unit=="m" && (key=="benchStroke_m" || key=="flexLimit_m" || key=="gap_m" || key=="peakTire_m" || key=="peakFlex_m" ||
        key.find("flex_m")!=std::string::npos || key.find("travel_m")!=std::string::npos)) return {"mm",1000};
    if(unit=="m/s^2")return {"m/s^2",1};
    return Air::display(key,unit);
}
bool numberSI(const QString& expression,const std::string& key,const std::string& unit,double& value,QString& issue) {
    const auto u=display(key,unit);
    auto src=expression.trimmed();
    // “5 1/rad” 中的 1 属于倒数单位，不能让表达式按两个相邻数字解析。
    static const QRegularExpression inverse(QStringLiteral(R"(^([+-]?(?:\d+(?:\.\d*)?|\.\d+)(?:[Ee][+-]?\d+)?)\s+(1/[^\s\[\]]+)$)"));
    const auto parts=inverse.match(src);
    if(parts.hasMatch())src=parts.captured(1)+"["+parts.captured(2)+"]";
    double v=0;
    if(!MotionOcc::parsePhysicalValue(src,u.symbol.isEmpty()?QString("1"):u.symbol,v,issue))return false;
    v/=u.multiplier;
    if(!std::isfinite(v))return reject(issue,"请输入有限数值。");
    value=v;issue.clear();return true;
}
QString header(const QString& title,const Air::Unit& u) {
    return title+(u.symbol.isEmpty()?QString():" ("+u.label()+")");
}
Air::Unit Header::display() const {return Fleet::display(unit=="m"?"stroke_m":"",unit);}
QString Header::title() const {return header(label,display());}

Grid grid(const sys::Assembly& a,Sheet sheet,int index) {
    Grid g;
    Header name{"名称","",false,{}};
    if(sheet==Sheet::Ports) {
        g.headers={name,{"前向 X","m"},{"左向 Y","m"},{"高度 Z","m"}};
        for(const auto& v:a.ports)g.rows.push_back({text(v.name),v.at.x_m,v.at.y_m,v.at.z_m});
    } else if(sheet==Sheet::Legs) {
        QStringList ports;
        for(const auto& v:a.ports)ports<<text(v.name);
        g.headers={name,{"安装口","",false,ports},{"构型","",false,{"直柱式","摇臂式","三支杆式"}},
            {"全伸高度","m"},{"支柱面积比",""},{"架体质量","kg"},{"摇臂半径","m"},{"连接耳半径","m"},
            {"斜撑偏距","m"},{"轮架俯仰惯量","kg*m^2"},{"轮架俯仰刚度","N*m/rad"},
            {"轮架俯仰阻尼","N*m*s/rad"},{"转向比",""}};
        for(const auto& v:a.gears)g.rows.push_back({text(v.name),text(v.socket),styleTitle(v.style),
            v.length_m,v.areaRatio,v.mass_kg,v.arm_m,v.lug_m,v.cant_m,v.pitchI_kgm2,v.pitchK_Nm_rad,
            v.pitchC_Nms_rad,v.steerRatio});
    } else if(sheet==Sheet::Wheels) {
        g.headers={name,{"前向 X","m"},{"左向 Y","m"},{"高度 Z","m"},{"半径","m"},{"质量","kg"},
                   {"转动惯量","kg*m^2"},{"附着比",""},{"制动比",""}};
        if(index>=0 && index<int(a.gears.size()))for(const auto& w:a.gears[size_t(index)].wheels)
            g.rows.push_back({text(w.name),w.at.x_m,w.at.y_m,w.at.z_m,w.radius_m,w.mass_kg,w.inertia_kgm2,w.grip,w.brakeRatio});
    } else if(sheet==Sheet::Modes) {
        g.headers={name,{"模态质量","kg"},{"频率","Hz"},{"阻尼比",""}};
        for(const auto& port:a.ports)g.headers.push_back({"振型 · "+text(port.name),""});
        for(const auto& v:a.modes) {
            Row row{text(v.name),v.mass_kg,v.frequency_Hz,v.damping};
            for(double value:v.shape)row<<value;
            g.rows<<row;
        }
    } else if(sheet==Sheet::Controls) {
        g.headers={{"时间","s"},{"转向","rad"},{"制动",""},{"油门",""},{"升降舵","rad"},{"副翼","rad"},{"方向舵","rad"}};
        for(const auto& v:a.commands)g.rows.push_back({v.time_s,v.steer_rad,v.brake,v.throttle,v.elevator_rad,v.aileron_rad,v.rudder_rad});
    } else {
        const bool spring=sheet==Sheet::Gas;
        g.headers={{"行程","m"},spring?Header{"净力","N"}:Header{"孔面积","m^2"}};
        for(const auto& v:(spring?a.strut.spring_N:a.strut.hole_m2))g.rows.push_back({v.stroke_m,v.value});
    }
    return g;
}
bool updateGrid(sys::Assembly& a,Sheet sheet,int index,const QVector<Row>& rows,QString& error) {
    auto next=a;
    auto h=grid(a,sheet,index).headers;
    if(sheet==Sheet::Ports && rows.size()!=int(a.ports.size()))return reject(error,"增减安装口时请使用添加或移除起落架。");
    if(sheet==Sheet::Legs && rows.size()!=int(a.gears.size()))return reject(error,"请先配置相同数量的起落架。");
    if(sheet==Sheet::Wheels && (index<0 || index>=int(a.gears.size())))return reject(error,"请选择起落架。");
    if(sheet==Sheet::Modes)next.modes.clear();
    if(sheet==Sheet::Controls)next.commands.clear();
    if(sheet==Sheet::Wheels)next.gears.at(size_t(index)).wheels.clear();
    if(sheet==Sheet::Gas)next.strut.spring_N.clear();
    if(sheet==Sheet::Holes)next.strut.hole_m2.clear();
    for(int i=0;i<rows.size();++i) {
        const auto& row=rows[i];
        if(row.size()!=h.size())return reject(error,"表格列数与当前参数不匹配。");
        auto name=[&](int col){return row[col].toString().trimmed().toStdString();};
        auto v=[&](int col){return row[col].toDouble();};
        if(sheet==Sheet::Ports) {
            for(size_t k=0;k<next.gears.size();++k) if(a.gears[k].socket==a.ports[size_t(i)].name)
                next.gears[k].socket=name(0);
            next.ports[size_t(i)]={name(0),{v(1),v(2),v(3)}};
        } else if(sheet==Sheet::Legs) {
            auto& g=next.gears[size_t(i)];
            g.name=name(0);g.socket=name(1);g.style=sys::Style(h[2].labels.indexOf(row[2].toString()));
            g.length_m=v(3);g.areaRatio=v(4);g.mass_kg=v(5);g.arm_m=v(6);g.lug_m=v(7);g.cant_m=v(8);
            g.pitchI_kgm2=v(9);g.pitchK_Nm_rad=v(10);g.pitchC_Nms_rad=v(11);g.steerRatio=v(12);
        } else if(sheet==Sheet::Wheels) {
            next.gears.at(size_t(index)).wheels.push_back({name(0),{v(1),v(2),v(3)},v(4),v(5),v(6),v(7),v(8)});
        } else if(sheet==Sheet::Modes) {
            sys::Mode m{name(0),v(1),v(2),v(3),{}};
            for(int j=4;j<h.size();++j)m.shape.push_back(v(j));
            next.modes.push_back(std::move(m));
        } else if(sheet==Sheet::Controls) {
            next.commands.push_back({v(0),v(1),v(2),v(3),v(4),v(5),v(6)});
        } else {
            auto& list=sheet==Sheet::Gas?next.strut.spring_N:next.strut.hole_m2;
            list.push_back({v(0),v(1)});
        }
    }
    if(auto e=sys::validateAssembly(next))return reject(error,text(e.message));
    a=std::move(next);error.clear();return true;
}

QString csvCell(const QString& s) {
    QString v=s;
    if(v.startsWith('=') || v.startsWith('+') || v.startsWith('@') ||
       (v.startsWith('-') && (v.size()<2 || !v[1].isDigit()))) v="'"+v;
    return "\""+v.replace("\"","\"\"")+"\"";
}
bool writeTable(const QString& path,const sys::Assembly& a,Sheet sheet,QString& error,int leg) {
    auto table=grid(a,sheet,leg);
    QStringList names;
    for(auto& f:table.headers)names<<csvCell(f.title());
    QString out=names.join(',')+"\r\n";
    for(const auto& row:table.rows) {
        QStringList items;
        for(int j=0;j<row.size();++j)items<<(table.headers[j].numeric?
            table.headers[j].display().format(row[j].toDouble(),16):csvCell(row[j].toString()));
        out+=items.join(',')+"\r\n";
    }
    return writeFile(path,QByteArray::fromHex("efbbbf")+out.toUtf8(),error);
}
namespace {
QStringList splitLine(const QString& line) {
    QString item;QStringList out;bool quotes=false;
    for(int i=0;i<line.size();++i) {
        auto ch=line.at(i);
        if(ch=='"') {
            if(quotes && i+1<line.size() && line.at(i+1)=='"') {item+=ch;++i;}
            else quotes=!quotes;
        } else if(!quotes && (ch==',' || ch=='\t')) {
            out<<item.trimmed();item.clear();
        } else item+=ch;
    }
    if(quotes)return {};
    out<<item.trimmed();
    return out;
}
}
bool readTable(const QString& path,sys::Assembly& a,Sheet sheet,QString& error,int leg) {
    QByteArray data;if(!readFile(path,data,error))return false;
    if(data.startsWith(QByteArray::fromHex("efbbbf")))data.remove(0,3);
    const auto src=QString::fromUtf8(data);
    if(src.contains(QChar(0xfffd)))return reject(error,"请使用 UTF-8 编码的表格。");
    auto lines=src.split('\n');
    if(lines.size()<2 || lines.size()>4100)return reject(error,"首行填写带单位的列名，后续为数据行。");
    auto labels=splitLine(lines.first());
    const auto h=grid(a,sheet,leg).headers;
    if(labels.size()!=h.size())return reject(error,"列数不符。可以先导出当前表格，按原列名填写后再导入。");
    QVector<int> map;
    QVector<QString> units;
    const QRegularExpression unit(R"(^(.+?)\s*[\(\[]([^\(\)\[\]]+)[\)\]]$)");
    for(int i=0;i<h.size();++i) {
        int column=-1;QString sourceUnit;
        for(int j=0;j<labels.size();++j) {
            auto match=unit.match(labels[j]);
            const auto name=match.hasMatch()?match.captured(1).trimmed():labels[j];
            if(name==h[i].label && !map.contains(j)) {
                column=j;sourceUnit=match.captured(2).trimmed();break;
            }
        }
        if(column<0 || sourceUnit.isEmpty()!=h[i].unit.empty())
            return reject(error,"列名或单位缺失，请核对 "+h[i].title()+"。");
        if(!sourceUnit.isEmpty()) {
            sourceUnit.replace("°","deg").replace("²","^2").replace("³","^3").replace("·","*");
            double check=0;
            if(!MotionOcc::convertPhysicalValue(1.,sourceUnit,h[i].display().symbol,check))
                return reject(error,h[i].label+" 的单位不匹配。");
        }
        map<<column;units<<sourceUnit;
    }
    QVector<Row> rows;
    for(int i=1;i<lines.size();++i) {
        if(lines[i].trimmed().isEmpty())continue;
        auto cells=splitLine(lines[i]);
        if(cells.size()!=h.size())return reject(error,QString("第 %1 行列数不符。").arg(i+1));
        Row row;
        for(int j=0;j<h.size();++j) {
            auto raw=cells[map[j]];
            if(!h[j].numeric) {row<<raw;continue;}
            bool ok=false;
            double v=raw.toDouble(&ok);
            if(!ok || !std::isfinite(v))return reject(error,QString("第 %1 行的 %2 不是有效数值。").arg(i+1).arg(h[j].label));
            if(!units[j].isEmpty()) {
                double z=0;
                if(!MotionOcc::convertPhysicalValue(v,units[j],h[j].display().symbol,z))
                    return reject(error,h[j].label+" 的量纲不匹配。");
                v=z/h[j].display().multiplier;
            }
            row<<v;
        }
        rows.push_back(row);
    }
    if(rows.isEmpty())return reject(error,"未读取到数据行。");
    return updateGrid(a,sheet,leg,rows,error);
}
}  // namespace MxMotionExt::Trial::Fleet
