#include "MotionMapping_p.h"
#include "../Engine/NativeMnfAssets.h"
#include "motion/utils/Parsermnf.h"

#include <QFileInfo>
#include <QRegularExpression>
#include <algorithm>
#include <cmath>

namespace MxMotionExt::Migration {
namespace {
using MnfData=motion::utils::MnfData;
using Matrix=Eigen::MatrixXd;
using Matrices=QMap<QString,Matrix>;
constexpr double radiansToDegrees=57.2957795130823208768;

bool fileContent(Preview& out,const Options& options,Entry& e,const QString& name,const QString& suffix,
                 InputFile& resource,QByteArray& data)
{
    QString path,reason;
    if (name.trimmed().isEmpty() || e.file<0 || e.file>=out.inputs.size()) {
        e.issue(QStringLiteral("缺少柔性体所需的 %1 文件").arg(suffix.toUpper()));return false;
    }
    if (!safeReference(out.inputs.at(e.file).path,options.resourceRoot,name,path,reason)) {
        e.issue(reason);return false;
    }
    const QFileInfo info(path);
    QFile file(path);
    if (info.suffix().compare(suffix,Qt::CaseInsensitive) || info.size()<=0 ||
        info.size()>MotionOcc::NativeMnfAssets::maxBytes || !file.open(QIODevice::ReadOnly)) {
        e.issue(QStringLiteral("请核对 %1 的格式及大小，每个附件上限为 64 MB").arg(info.fileName()));return false;
    }
    data=file.read(MotionOcc::NativeMnfAssets::maxBytes+1);
    if (data.size()!=info.size() || file.error()!=QFile::NoError) {
        e.issue(QStringLiteral("读取附件不完整，请重新检查"));return false;
    }
    resource={path,QCryptographicHash::hash(data,QCryptographicHash::Sha256),info.fileName(),{}};
    e.dependsOn<<resource.label;
    for (const auto& existing:out.inputs) if (existing.path.compare(path,Qt::CaseInsensitive)==0) {
        if (existing.digest==resource.digest) return true;
        e.issue(QStringLiteral("同一附件在检查过程中发生变化，请重新选择"));return false;
    }
    out.inputs.append(resource);
    return true;
}

// 模态矩阵文本使用定长数值，允许行优先、列优先及显式非零项三种布局。
// 逐块限制展开后的尺寸和非零索引，不能把缺失的矩阵作为零矩阵补齐。
QString readMatrices(const QByteArray& bytes,Matrices& result,const QSet<QString>& expect,const Units& units)
{
    if (bytes.contains('\0')) return "矩阵附件不是支持的文本格式";
    const auto lines=QString::fromLatin1(bytes).split('\n');
    if (lines.size()<5 || !lines.first().startsWith("ADAMSMAT2 ")) return "模态矩阵版本或表头无法确认";
    const auto header=lines.first().simplified().toUpper();
    if (units.length!=1. || units.mass!=1. || units.force!=1. || units.time!=1. ||
        !header.contains(" KILOGRAM MILLIMETER SECOND NEWTON ")) return "矩阵附件须采用毫米、千克、秒和牛顿制";
    const int n=lines.at(1).trimmed().toInt();
    if (n!=expect.size() || n<1 || n>32) return "模态矩阵声明数与文件不符";
    int at=2;
    QSet<QString> found;
    while (at<lines.size() && found.size()<n) {
        for (const auto& name:lines.at(at++).simplified().split(' ',QString::SkipEmptyParts)) {
            if (!expect.contains(name) || found.contains(name)) return "矩阵索引存在重复或未声明的矩阵";
            found.insert(name);
        }
    }
    static const QRegularExpression layout(R"(^([A-Z0-9_]+) (FULL (RORDER|CORDER)|SPARSE) (\d+) (\d+) (\d+) \(.*\)$)");
    qint64 total=0;
    while (at<lines.size()) {
        const auto row=lines.at(at++).simplified();
        if (row.isEmpty()) continue;
        const auto fields=layout.match(row);
        const auto name=fields.captured(1);
        if (!fields.hasMatch() || !expect.contains(name) || result.contains(name))
            return QStringLiteral("模态矩阵分块不完整，请核对第 %1 行").arg(at);
        const bool sparse=fields.captured(2)=="SPARSE";
        const bool column=fields.captured(3)=="CORDER";
        const int rows=fields.captured(4).toInt(),cols=fields.captured(5).toInt(),count=fields.captured(6).toInt();
        const auto size=qint64(rows)*cols;
        if (size<=0 || size>8000000-total || count<0 || count>size || (!sparse && count!=size))
            return "矩阵尺寸或数据量不符合要求";
        total+=size;
        Matrix values=Matrix::Zero(rows,cols);
        QSet<int> used;
        int k=0;
        while (k<count && at<lines.size()) {
            const auto cells=lines.at(at++).simplified().split(' ',QString::SkipEmptyParts);
            if (cells.isEmpty()) continue;
            if (sparse) {
                if (cells.size()!=3) return name+" 的稀疏矩阵行不完整";
                const int i=cells[0].toInt(),j=cells[1].toInt();
                if (i<=0 || j<=0 || i>rows || j>cols || used.contains((i-1)*cols+j-1) ||
                    !number(cells[2],values(i-1,j-1))) return name+" 的非零项重复或行列位置无效";
                used.insert((i-1)*cols+j-1);++k;
            } else for (const auto& cell:cells) {
                if (k>=count || !number(cell,values(column?k%rows:k/cols,column?k/rows:k%cols)))
                    return name+" 的矩阵值无法确认";
                ++k;
            }
        }
        if (k!=count || !values.allFinite()) return name+" 的数据缺失或非有限";
        result.insert(name,std::move(values));
    }
    return result.size()==n?QString():QStringLiteral("文件未包含声明的所有矩阵");
}

QString matricesFor(Preview& out,const Options& options,const QVector<Entry*>& records,
                    Entry& row,const Units& units,Matrices& values,QVector<Entry*>& attached)
{
    const auto ids=splitList(field(row,"MATRICES"),",");
    QMap<QString,Entry*> definitions;
    for (auto* e:records) if (e->type=="MATRIX") {
        if (definitions.contains(e->key)) return "矩阵定义重复，不能唯一确定来源";
        definitions.insert(e->key,e);
    }
    QString name;
    QSet<QString> expect;
    for (const auto& id:ids) {
        auto* matrix=definitions.value(id.trimmed());
        if (!matrix) return "柔性体未找到所引用的矩阵";
        checkFields(*matrix,"FILE NAME COMMENTS");
        checkFlags(*matrix,{});
        const auto file=field(*matrix,"FILE");
        const auto label=field(*matrix,"NAME").toUpper();
        if (file.isEmpty() || label.isEmpty() || (!name.isEmpty() && file!=name) || expect.contains(label))
            return "柔性体需要同一矩阵文件中唯一的对应矩阵";
        name=file;expect.insert(label);attached.append(matrix);
        row.dependsOn<<label;
    }
    if (expect.isEmpty()) return "求解文件未列出模态矩阵，请提供完整的矩阵声明";
    QByteArray bytes;
    InputFile resource;
    if (!fileContent(out,options,row,name,"mtx",resource,bytes)) return "模态矩阵附件缺失或无法读取";
    return readMatrices(bytes,values,expect,units);
}

// 对比源端求解时真正使用的矩阵。MNF 使用自己的单位，矩阵附件已按求解文件的单位转换。
QString compareMatrices(const Matrices& source,const MnfData& data,QSet<int>& declared)
{
    if (source.isEmpty()) return {};
    const auto& selected=data.matrices.at("SELNOD").data;
    const auto& modes=data.matrices.at("SELMOD").data;
    QMap<int,int> index;
    for (int k=0;k<selected.rows();++k) index[int(selected(k,0))]=k;
    const auto& nl=source.constFind("SELNOD");
    if (nl==source.cend() || nl->cols()!=5 || !source.contains("SELMOD")) return "求解矩阵未列出节点或保留振型";
    const double mass=data.units.si_mass;
    const double length=data.units.si_length*1000.;
    const double inertia=mass*length*length;
    QVector<int> order;
    for (int k=0;k<nl->rows();++k) {
        const double id=(*nl)(k,0);
        if (id<1 || id>2147483647. || id!=std::floor(id) || !index.contains(int(id)) || declared.contains(int(id)))
            return "矩阵中的节点与模态附件不符";
        const int actual=index[int(id)];
        declared.insert(int(id));
        order<<actual;
        if (((*nl).block<1,3>(k,1)-selected.block<1,3>(actual,1)*length).norm()>1.e-5 ||
            (*nl)(k,4)!=selected(actual,4))
            return QStringLiteral("节点 %1 的位置或接口标记与模态附件不符").arg(int(id));
    }
    const QSet<QString> needed{"SELNOD","SELMOD","GENSTIFF","INVAR1","INVAR2","INVAR3","INVAR4",
                               "INVAR6","INVAR7","INVAR8","T_MODE","R_MODE"};
    for (const auto& id:needed) if (!source.contains(id)) return id+" 矩阵缺失，需核对求解文件";
    for (auto it=source.cbegin();it!=source.cend();++it) {
        const auto& name=it.key();
        if (name=="SELNOD") continue;
        if (!needed.contains(name) && name!="INVAR5" && name!="INVAR9") return "附加矩阵 "+name+" 的物理意义尚未确认";
        const auto matrix=data.matrices.find(name.toStdString());
        if (matrix==data.matrices.end()) return name+" 在模态文件中缺失";
        const auto& raw=matrix->second.data;
        const auto& expected=it.value();
        const bool nodal=name=="T_MODE" || name=="R_MODE";
        const auto n=modes.rows();
        if (n<=0 || raw.rows()!=expected.rows() ||
            expected.cols()!=(nodal?n*order.size():raw.cols()) || (nodal && raw.cols()!=n*selected.rows()))
            return name+" 的矩阵尺寸与保留振型不符";
        const double factor=name=="INVAR1"?mass:(name=="INVAR2" || name=="INVAR3")?mass*length:
            name.startsWith("INVAR")?inertia:name=="GENSTIFF"?length*data.units.si_force:name=="T_MODE"?length:1.;
        double worst=0.;
        for (int j=0;j<expected.cols();++j) {
            const int actual=nodal?int(order[j/n]*n+(j%n)):j;
            for (int k=0;k<expected.rows();++k) {
                const double converted=raw(k,actual)*factor;
                if (!std::isfinite(converted)) return name+" 中存在无效系数";
                worst=std::max(worst,std::abs(converted-expected(k,j))/std::max(1.,std::abs(expected(k,j))));
            }
        }
        if (worst>1.e-6)
            return QStringLiteral("%1 系数与模态附件不同，最大归一化差 %2").arg(name).arg(worst,0,'g',6);
    }
    return {};
}

QString selectModes(const Matrices& matrices,const Entry* settings,motion::utils::MnfParseOptions& options)
{
    QStringList items;
    if (!matrices.isEmpty()) {
        const auto it=matrices.constFind("SELMOD");
        if (it==matrices.cend() || it->cols()!=2) return "矩阵附件缺少振型序号或频率";
        for (int i=0;i<it->rows();++i) items<<QString::number((*it)(i,0),'g',17);
    } else if (settings && settings->fields.contains("SELECTED_MODES")) {
        items=splitList(field(*settings,"SELECTED_MODES"));
        if (items.isEmpty()) return "选用的振型列表为空";
    }
    if (items.size()>4096) return "保留振型过多，请在源模型中核对选用范围";
    QSet<int> seen;
    for (const auto& s:items) {
        bool ok=false;
        const int id=s.toInt(&ok);
        if (!ok || id<=0 || seen.contains(id)) return "保留振型包含重复或无效的阶次";
        seen.insert(id);
        options.mode_ids.push_back(id);
    }
    return {};
}
} // namespace

void Mapper::modalPart(Entry& e)
{
    if (e.fields.contains("BDF_FILE") || e.fields.contains("DB_FILE")) {
        e.issue("非线性有限元或数据库柔性体需要对应的材料、网格及运行环境，不能按线性振型替代");return;
    }
    if (command) checkFields(e,"FLEXIBLE_BODY_NAME MODAL_NEUTRAL_FILE_NAME ADAMS_ID DAMPING_RATIO LOCATION ORIENTATION COMMENTS");
    else checkFields(e,"MNF_FILE MATRICES INVARIANTS CRATIO DMODE VMODE QG REULER NAME COMMENTS");
    checkFlags(e,{});
    const auto key=command?normalized(e.key):"flex/"+normalized(e.key);
    if (e.key.isEmpty() || parts.contains(key)) {
        e.issue("柔性体重名或标识不明确，不能选择附件");return;
    }
    Part part;
    part.key=e.key;
    part.id=parts.size();
    part.definition=&e;
    Frame origin;
    if (command && !e.context.isEmpty()) {
        const auto parent=parts.constFind(reference(e.context));
        if (parent==parts.cend()) {e.issue("柔性体的参考坐标系不存在");return;}
        origin=parent.value();
    }
    static_cast<Frame&>(part)=frame(e,origin);
    const auto ref=field(e,"MODAL_NEUTRAL_FILE_NAME MNF_FILE");
    InputFile resource;
    QByteArray bytes;
    if (!fileContent(out,options,e,ref,"mnf",resource,bytes)) return;
    const auto file=MotionOcc::NativeMnfAssets::fileName(resource.digest);
    if (!modalFiles.contains(file)) {
        modalBytes+=bytes.size();
        if (modalBytes>MotionOcc::NativeMnfAssets::maxBytes || modalFiles.size()>=256) {
            e.issue("工程模态附件总量过大，请拆分模型或减少保留的节点与振型");return;
        }
        modalFiles[file]=QString::fromLatin1(bytes.toBase64());
    }
    // 解析本次预检冻结的字节，避免读取期间同名附件被替换。
    QTemporaryDir temp;
    QFile copy(temp.filePath("part.mnf"));
    if (!temp.isValid() || !copy.open(QIODevice::WriteOnly|QIODevice::NewOnly) ||
        copy.write(bytes)!=bytes.size() || !copy.flush()) {
        e.issue("无法创建模态附件的只读检查副本");return;
    }
    copy.close();
    Entry* settings=nullptr;
    if (command) for (auto* row:rows) if (row->type=="FLEX_MODES" && normalized(row->key)==key) {
        if (settings) {e.issue("同一柔性体有多份振型初态，需核对先后顺序");return;}
        checkFields(*row,"FLEXIBLE_BODY_NAME SELECTED_MODES INITIAL_DISPLACEMENTS INITIAL_VELOCITIES COMMENTS");
        checkFlags(*row,{});
        settings=row;
    }
    Matrices matrices;
    QVector<Entry*> attachments;
    if (!command) {
        const auto reason=matricesFor(out,options,rows,e,u,matrices,attachments);
        if (!reason.isEmpty()) {e.issue(reason);return;}
    }
    motion::utils::MnfParseOptions parse;
    parse.include_surface_topology=true;
    parse.include_all_nodes=true;
    const auto pattern=field(e,"INVARIANTS","T:T:F:F:F:T:T:T:F").toUpper().remove(' ');
    const bool full=pattern=="T:T:F:F:T:T:T:T:T";
    if (!full && pattern!="T:T:F:F:F:T:T:T:F") {
        e.issue("选用的惯性耦合项无法完整还原，请核对柔性体设置");return;
    }
    if (!command && (full!=matrices.contains("INVAR5") || full!=matrices.contains("INVAR9"))) {
        e.issue("二次惯性耦合与矩阵声明不一致");return;
    }
    parse.include_quadratic_invariants=full;
    const auto selection=selectModes(matrices,settings,parse);
    if (!selection.isEmpty()) {e.issue(selection);return;}
    ModalPart modal;
    modal.source=&e;
    const int id=modalParts.size();
    auto definition=entity(id,displayName(e,"柔性体",id));
    definition["targetBodyId"]=part.id;
    definition["referenceTranslationMm"]=values(part.p);
    // 由初始姿态提取 ZYX 分解。俯仰接近直角时将横滚并入偏航，仍保持旋转矩阵不变。
    const double horizontal=std::hypot(part.r(0,0),part.r(1,0));
    const double pitch=std::atan2(-part.r(2,0),horizontal);
    const double roll=horizontal>1.e-12?std::atan2(part.r(2,1),part.r(2,2)):0.;
    const double yaw=horizontal>1.e-12?std::atan2(part.r(1,0),part.r(0,0)):std::atan2(-part.r(0,1),part.r(1,1));
    definition["referenceEuler321Deg"]=values(Vec(roll,pitch,yaw)*radiansToDegrees);
    definition["mnfFile"]=file;
    definition["sourceModalFile"]=resource.label;
    definition["sourceModalDigest"]=QString::fromLatin1(resource.digest.toHex());
    definition["quadraticInvariants"]=full;
    const auto ratio=field(e,"DAMPING_RATIO CRATIO");
    if (!ratio.isEmpty()) {
        double damping=0;
        if (!number(ratio,damping) || damping<0. || damping>10.) {
            e.issue("模态阻尼须为非负常数，频率函数或外部回调需要单独核对");return;
        }
        definition["modalDampingRatio"]=damping;
        definition["dampingType"]=1;
        definition["useCustomModalDamping"]=true;
    } else e.notes<<"模态阻尼按固有频率分段设置";
    try {
        const auto data=motion::utils::MotionParserMnf().Parse(copy.fileName().toUtf8().toStdString(),parse);
        const auto& nodes=data.matrices.at("SELNOD").data;
        const auto& modes=data.matrices.at("SELMOD").data;
        if (nodes.cols()<5 || nodes.rows()<1 || !nodes.allFinite() || modes.rows()<=0 || modes.cols()!=2 ||
            modes.rows()>4096 || !modes.allFinite() || (!parse.mode_ids.empty() && int(parse.mode_ids.size())!=modes.rows())) {
            e.issue("模态文件缺少有效的节点、振型或频率");return;
        }
        QSet<int> declared;
        const auto issue=compareMatrices(matrices,data,declared);
        if (!issue.isEmpty()) {e.issue(issue);return;}
        const double mass=data.units.si_mass, length=1000.*data.units.si_length;
        modal.mass=data.matrices.at("INVAR1").data(0,0)*mass;
        if (!std::isfinite(modal.mass) || modal.mass<=0 || !std::isfinite(length) || length<=0) {
            e.issue("模态文件的质量或长度单位无效");return;
        }
        const Vec center=data.matrices.at("INVAR2").data.transpose()*(mass*length/modal.mass);
        const Mat inertia=data.matrices.at("INVAR7").data*(mass*length*length)
            -modal.mass*(center.squaredNorm()*Mat::Identity()-center*center.transpose());
        modal.center=part.p+part.r*center;
        modal.inertia=part.r*(.5*(inertia+inertia.transpose()))*part.r.transpose();
        if (!modal.center.allFinite() || !modal.inertia.allFinite() ||
            Eigen::SelfAdjointEigenSolver<Mat>(modal.inertia,Eigen::EigenvaluesOnly).eigenvalues().minCoeff()<=0) {
            e.issue("柔性体质心或惯性张量无效");return;
        }
        for (int k=0;k<nodes.rows();++k) {
            const int node=int(nodes(k,0));
            if (!declared.isEmpty() && !declared.contains(node)) continue;
            if (node<=0 || modal.nodes.contains(node)) {e.issue("模态节点号重复或无效");return;}
            modal.nodes[node]=part.p+part.r*(nodes.block<1,3>(k,1).transpose()*length);
            if (nodes(k,4)!=0) modal.interfaces.insert(node);
        }
        QJsonArray ids,freqs;
        for (int k=0;k<modes.rows();++k) {
            if (modes(k,1)<=0. || (!parse.mode_ids.empty() && modes(k,0)!=parse.mode_ids[k])) {
                e.issue("振型顺序或频率无效，请排除刚体模态");return;
            }
            ids.append(int(modes(k,0)));freqs.append(modes(k,1));
        }
        for (const auto& attr:{"DMODE","VMODE","INITIAL_DISPLACEMENTS","INITIAL_VELOCITIES"}) {
            const auto* state=settings?settings:&e;
            if (!state->fields.contains(attr)) continue;
            const auto items=splitList(field(*state,attr));
            double value=0.;
            if (items.size()!=modes.rows() || std::any_of(items.cbegin(),items.cend(),
                [&](const QString& v){return !number(v,value) || value!=0.;})) {
                e.issue("非零或不完整的模态初始位移、初始速度不能按静止处理");return;
            }
        }
        definition["sourceModeIds"]=ids;
        definition["sourceFrequenciesHz"]=freqs;
        definition["sourceNodeCount"]=int(nodes.rows());
        definition["sourceMnfVersion"]=data.version;
        e.notes<<QStringLiteral("模态文件版本 %1，%2 个节点，%3 阶振型，首阶 %4 Hz，质量 %5 kg")
            .arg(data.version).arg(nodes.rows()).arg(modes.rows()).arg(modes(0,1),0,'g',9).arg(modal.mass,0,'g',9);
        if (!matrices.isEmpty()) e.notes<<QStringLiteral("已核对 %1 个矩阵与原始振型、接口及量纲").arg(matrices.size());
        if (data.surface_triangles.empty()) e.issue("附件中没有显示用的表面网格，不能检查面接触",false);
    } catch (const std::exception&) {
        e.issue("模态文件不能完整读取，请核对文件版本、振型阶次与节点表");return;
    }
    if (settings) settings->bind("importedMnfBodies",id);
    for (auto* item:attachments) item->bind("importedMnfBodies",id);
    parts.insert(key,part);
    modal.definition=definition;
    modalParts.insert(part.id,modal);
}

void Mapper::modalMarker(Entry& e,const Part& body,Marker& marker)
{
    const auto& modal=modalParts[body.id];
    bool ok=false;
    const int node=field(e,"NODE_ID").toInt(&ok);
    if (!ok || !modal.nodes.contains(node)) {
        e.issue("柔性体标记点需要明确的单个附着节点，并在模态节点表中存在");return;
    }
    const bool generated=command && e.key.section('.',-1).startsWith("INT_NODE_",Qt::CaseInsensitive);
    if (generated && (!modal.interfaces.contains(node) || e.key.section('_',-1).toInt()!=node)) {
        e.issue("自动接口与源文件节点不一致，不能按最近节点替换");return;
    }
    const auto point=modal.nodes.value(node);
    const bool placed=e.fields.contains("LOCATION") || e.fields.contains("QP");
    const double offset=placed?(marker.p-point).norm():0.;
    if (!std::isfinite(offset) || (generated && offset>1.e-5)) {
        e.issue("自动接口与节点位置不符或标记位置无效，请核对网格和参考系");return;
    }
    // 显式点位与附着节点是两个独立数据。引擎在未变形构型中计算相对坐标架，
    // 后续由原节点的平动和转动共同带动偏置点，不能直接吸附到最近节点。
    if (!placed || generated) marker.p=point;
    else if (offset>1.e-5) e.notes<<QStringLiteral("保持标记点相对附着节点的刚性偏置 %1 mm").arg(offset,0,'g',10);
    marker.modalNode=node;
    e.dependsOn<<body.key;
    e.notes<<QStringLiteral("沿用模态附件中记录的附着节点 %1").arg(node);
}

void Mapper::modalJoint(Entry& row,const Marker& marker,int joint)
{
    auto it=modalParts.find(marker.body);
    if (it==modalParts.end()) return;
    if (marker.modalNode<=0) {
        row.issue("该运动副的柔性体端没有明确的附着节点");return;
    }
    it->binding[QString::number(joint)]=marker.modalNode;
}

void Mapper::bindModalParts()
{
    for (auto it=modalParts.begin();it!=modalParts.end();++it) {
        it->definition["jointBindings"]=it->binding;
        add(*it->source,"importedMnfBodies",it->definition);
    }
}
} // namespace MxMotionExt::Migration
