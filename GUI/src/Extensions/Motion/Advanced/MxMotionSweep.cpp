#include "MxMotionGeometry.h"
#include "MxCableEnvelopeGrid.h"
#include "NativeCableStudy.h"
#include <set>
#include <BRepAlgoAPI_Common.hxx>
#include <BRepBndLib.hxx>
#include <BRepBuilderAPI_Copy.hxx>
#include <BRepCheck_Analyzer.hxx>
#include <BRepGProp.hxx>
#include <BRepMesh_IncrementalMesh.hxx>
#include <BRepPrimAPI_MakeBox.hxx>
#include <BRep_Builder.hxx>
#include <BRep_Tool.hxx>
#include <Bnd_Box.hxx>
#include <GProp_GProps.hxx>
#include <Poly_Triangulation.hxx>
#include <TopExp_Explorer.hxx>
#include <TopoDS.hxx>
#include <TopoDS_Compound.hxx>
#include <TopoDS_Face.hxx>
#include <gp_QuaternionSLerp.hxx>
#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <tuple>
#include <stdexcept>

namespace MxMotionCore {
namespace {
using namespace MotionOcc;
using Vec=gp_XYZ;
using Triangle=std::array<Vec,3>;
using Row=std::pair<int,int>; // Z 层，Y 行
using Span=std::pair<int,int>; // [X 起点，X 终点)
using Rows=std::map<Row,std::vector<Span>>;
[[noreturn]] void fail(const QString& s){throw std::runtime_error(s.toStdString());}
void checkProgress(const GeometryProgress& p,int n) {if(p && !p(n)) fail("已取消生成包络。");}
void limit(){fail("本次包络的网格或补采量过大。请增大网格尺寸，或缩短计算区间。");}

struct Pose {
    Vec center{0,0,0};
    gp_Quaternion q;
};
Pose pose(const RigidFrame& frame,int body) {
    if(body<0) return {};
    for(const auto& b:frame.bodies) if(b.bodyId==body) {
        const auto& v=b.positionMm;const auto& r=b.rotation;
        gp_Quaternion q(r[1],r[2],r[3],r[0]);
        if(!std::isfinite(v[0]+v[1]+v[2]+q.SquareNorm()) || q.SquareNorm()<1.e-15) fail("位姿无效。");
        q.Normalize();return {{v[0],v[1],v[2]},q};
    }
    fail(QString("帧中未找到运动体 #%1。").arg(body));
}
double angle(const Pose& a,const Pose& b){return 2*std::acos(std::min(1.,std::abs(a.q.Dot(b.q))));}
gp_Trsf between(const Pose& a,const Pose& b,double t) {
    gp_Trsf x;
    x.SetRotation(gp_QuaternionSLerp::Interpolate(a.q,b.q,t));
    x.SetTranslationPart(gp_Vec(a.center*(1-t)+b.center*t));
    return x;
}
std::vector<Triangle> discretize(const TopoDS_Shape& local,double chord,double& radius,const GeometryProgress& cb) {
    if(local.IsNull()) fail("尚未选择可计算的实体。");
    auto copy=BRepBuilderAPI_Copy(local,true,false).Shape();
    if(!BRepCheck_Analyzer(copy).IsValid()) fail("源实体几何无效。");
    // 禁止把开放曲面填充为实体。构件可由多个闭合实体组成。
    for(TopExp_Explorer extra(copy,TopAbs_FACE,TopAbs_SOLID);extra.More();extra.Next())
        fail("包络需要闭合实体，所选构件中含独立曲面。");
    BRepMesh_IncrementalMesh mesh(copy,chord,false,.14,false);
    if(!mesh.IsDone()) fail("包络源几何离散失败。");
    std::vector<Triangle> triangles;
    for(TopExp_Explorer it(copy,TopAbs_FACE);it.More();it.Next()) {
        auto face=TopoDS::Face(it.Current());
        TopLoc_Location loc;
        auto tri=BRep_Tool::Triangulation(face,loc);
        if(tri.IsNull() || !tri->NbTriangles()) fail("源实体有无法离散的面。");
        for(int i=1;i<=tri->NbTriangles();++i) {
            int a,b,c;tri->Triangle(i).Get(a,b,c);
            if(face.Orientation()==TopAbs_REVERSED) std::swap(b,c);
            Triangle t{tri->Node(a).Transformed(loc.Transformation()).XYZ(),
                       tri->Node(b).Transformed(loc.Transformation()).XYZ(),
                       tri->Node(c).Transformed(loc.Transformation()).XYZ()};
            for(const auto& v:t) radius=std::max(radius,v.Modulus());
            triangles.push_back(t);
            if(triangles.size()>2000000) limit();
        }
        checkProgress(cb,2);
    }
    if(triangles.empty() || !std::isfinite(radius)) fail("没有有效的闭合实体。");
    return triangles;
}
int index(double x) {
    if(!std::isfinite(x) || std::abs(x)>1.e8) limit();
    return static_cast<int>(std::floor(x));
}
struct Polygon {
    std::array<Vec,12> points{};
    int count=0;
    void add(const Vec& p){points[count++]=p;}
    std::pair<double,double> extent(int axis) const {
        double a=points[0].Coord(axis),b=a;
        for(int i=1;i<count;++i){double v=points[i].Coord(axis);a=std::min(a,v);b=std::max(b,v);}
        return {a,b};
    }
    Polygon clip(int axis,double plane,bool lower) const {
        Polygon result;
        if(!count) return result;
        Vec a=points[count-1];
        double d0=a.Coord(axis)-plane;
        for(int i=0;i<count;++i) {
            const auto& b=points[i];const double d1=b.Coord(axis)-plane;
            const bool in0=lower?d0>=0:d0<=0, in1=lower?d1>=0:d1<=0;
            if(in0!=in1) result.add(a+(b-a)*(d0/(d0-d1)));
            if(in1) result.add(b);
            a=b;d0=d1;
        }
        return result;
    }
    Polygon slab(int axis,int k) const {return clip(axis,k,true).clip(axis,k+1.,false);}
};

void compress(std::vector<Span>& a) {
    std::sort(a.begin(),a.end());
    size_t n=0;
    for(const auto span:a) {
        if(n && span.first<=a[n-1].second) a[n-1].second=std::max(a[n-1].second,span.second);
        else a[n++]=span;
    }
    a.resize(n);
}
void mergeRow(Rows& dest,Row key,const std::vector<Span>& src,int pad=0) {
    if(dest.size()>500000) limit();
    auto& row=dest[key];
    for(const auto& span:src) row.emplace_back(span.first-pad,span.second+pad);
    compress(row);
}
struct Raster {
    struct Boundary {
        std::vector<Span> shell;
        std::vector<std::pair<double,int>> crossings;
    };
    std::map<Row,Boundary> data;
    size_t operations=0;
    // 先将三角形逐层裁剪，保留实际接触到的网格单元。再按穿越方向的绕数填充内部。
    // 水平射线略微偏离单元中心以避开共边，方向相反的空腔表面自动抵消。
    void triangle(const Triangle& t) {
        Polygon p;for(auto& v:t) p.add(v);
        const auto u=t[1]-t[0],v=t[2]-t[0];
        const double nx=u.Y()*v.Z()-u.Z()*v.Y();
        auto range=p.extent(3);
        const int k0=index(range.first),k1=index(range.second);
        if(k1-k0>20000) limit();
        for(int k=k0;k<=k1;++k) {
            auto slice=p.slab(3,k);
            if(!slice.count) continue;
            const auto ys=slice.extent(2);
            int j0=index(ys.first),j1=index(ys.second);
            if(j1-j0>20000) limit();
            for(int j=j0;j<=j1;++j) {
                if(++operations>3500000 || data.size()>500000) limit();
                auto row=slice.slab(2,j);
                if(!row.count) continue;
                const auto bounds=row.extent(1);
                auto& b=data[{k,j}];
                b.shell.emplace_back(index(bounds.first),index(bounds.second)+1);
                if(std::abs(nx)<1.e-18) continue;
                const double y=j+.500000271828-t[0].Y(),z=k+.500000314159-t[0].Z();
                const double a=(y*v.Z()-z*v.Y())/nx,c=(z*u.Y()-y*u.Z())/nx;
                if(a>=0 && c>=0 && a+c<=1)
                    b.crossings.emplace_back(t[0].X()+a*u.X()+c*v.X(),nx>0?1:-1);
            }
        }
    }
    void append(Rows& result,size_t& imprecise) {
        for(auto& item:data) {
            auto& crossings=item.second.crossings;
            auto& spans=item.second.shell;
            std::sort(crossings.begin(),crossings.end());
            int winding=0,start=0;
            for(auto hit:crossings) {
                if(winding==0) start=index(hit.first);
                winding+=hit.second;
                if(winding==0) spans.emplace_back(start,index(hit.first)+1);
            }
            if(winding!=0 && !spans.empty()) {
                // 退化的共边射线取该行外包，防止出现未标明的孔洞。
                int l=spans[0].first,h=spans[0].second;
                for(auto s:spans){l=std::min(l,s.first);h=std::max(h,s.second);}
                spans={{l,h}};++imprecise;
            }
            compress(spans);mergeRow(result,item.first,spans);
        }
    }
};
struct Box {int x0,x1,y0,y1,z0,z1;};
std::vector<Box> boxes(const Rows& rows) {
    std::vector<Box> slabs;
    std::map<Span,size_t> active;
    for(const auto& item:rows) {
        auto [z,y]=item.first;
        for(auto span:item.second) {
            auto it=active.find(span);
            if(it!=active.end() && slabs[it->second].z0==z && slabs[it->second].y1==y)
                ++slabs[it->second].y1;
            else {
                active[span]=slabs.size();
                slabs.push_back({span.first,span.second,y,y+1,z,z+1});
                if(slabs.size()>1000000) limit();
            }
        }
    }
    std::vector<Box> list;
    std::map<std::array<int,4>,size_t> lookup;
    for(const auto& b:slabs) {
        const std::array<int,4> key{b.x0,b.x1,b.y0,b.y1};
        auto it=lookup.find(key);
        if(it!=lookup.end() && list[it->second].z1==b.z0) ++list[it->second].z1;
        else {lookup[key]=list.size();list.push_back(b);}
    }
    return list;
}
Rows expand(const Rows& src,double radius,const GeometryProgress& cb) {
    if(!(radius>=0 && radius<=60)) limit();
    Rows result;
    const int margin=int(std::ceil(radius));
    size_t count=0;
    // 两个离散单元的最短距离不大于扩张量时保留。行程补偿与安全间隙分开记录。
    for(int dz=-margin;dz<=margin;++dz) for(int dy=-margin;dy<=margin;++dy) {
        double y=std::max(0,std::abs(dy)-1),z=std::max(0,std::abs(dz)-1);
        double x2=radius*radius-y*y-z*z;
        if(x2<0) continue;
        const int dx=int(std::ceil(std::sqrt(x2)));
        checkProgress(cb,77);
        for(const auto& item:src) {
            if((count+=item.second.size())>15000000) limit();
            mergeRow(result,{item.first.first+dz,item.first.second+dy},item.second,dx);
        }
    }
    return result;
}
Bnd_Box bounds(const TopoDS_Shape& shape) {
    Bnd_Box box;
    BRepBndLib::Add(shape,box,false);
    if(box.IsVoid() || box.IsOpen()) fail("无法确定实体范围。");
    return box;
}
bool commonVolume(const TopoDS_Shape& a,const TopoDS_Shape& b) {
    BRepAlgoAPI_Common common;
    common.SetNonDestructive(true);
    TopTools_ListOfShape list,tools;
    list.Append(a);tools.Append(b);
    common.SetArguments(list);common.SetTools(tools);
    common.Build();
    if(!common.IsDone() || common.HasErrors() || common.Shape().IsNull()) fail("实体相交计算失败，请检查障碍物几何。");
    GProp_GProps props;
    BRepGProp::VolumeProperties(common.Shape(),props,true);
    return std::abs(props.Mass())>1.e-9;
}

// 只枚举行端及与邻行的差集，不遍历整块体积。等长四边形在相邻台阶处共用顶点。
void exterior(const Rows& rows,SweepResult& out,const GeometryProgress& progress) {
    using Key=std::array<int,3>;
    std::map<Key,uint32_t> indices;
    const double h=out.cellMm;
    auto number=[&](const Key& v) {
        const auto n=static_cast<uint32_t>(out.vertices.size());
        auto inserted=indices.emplace(v,n);
        if(inserted.second)out.vertices.push_back({v[0]*h,v[1]*h,v[2]*h});
        return inserted.first->second;
    };
    int64_t tripleVolume=0;
    auto face=[&](Key a,int axis,int sign) {
        if(out.quads.size()>=1500000)limit();
        if(out.quads.size()%8192==0)checkProgress(progress,91);
        tripleVolume+=int64_t(sign)*a[axis];
        Key b=a,d=a;
        ++b[(axis+(sign>0?1:2))%3];
        ++d[(axis+(sign>0?2:1))%3];
        Key c=b;++c[(axis+(sign>0?2:1))%3];
        out.quads.push_back({number(a),number(b),number(c),number(d)});
    };
    for(const auto& entry:rows) {
        const auto z=entry.first.first,y=entry.first.second;
        for(const auto& span:entry.second) {
            face({span.first,y,z},0,-1);
            face({span.second,y,z},0,1);
        }
        for(int axis:{1,2})for(int sign:{-1,1}) {
            const auto other=rows.find({z+(axis==2?sign:0),y+(axis==1?sign:0)});
            size_t start=0;
            for(const auto& span:entry.second) {
                int from=span.first;
                auto addUntil=[&](int end){
                    while(from<end){
                        face({from,y+(axis==1 && sign>0?1:0),z+(axis==2 && sign>0?1:0)},axis,sign);
                        ++from;
                    }
                };
                if(other!=rows.end()) {
                    const auto& neighbor=other->second;
                    while(start<neighbor.size() && neighbor[start].second<=from)++start;
                    for(size_t i=start;i<neighbor.size() && neighbor[i].first<span.second;++i) {
                        addUntil(neighbor[i].first);
                        from=std::max(from,neighbor[i].second);
                        if(from>=span.second)break;
                    }
                }
                addUntil(span.second);
            }
        }
    }
    if(out.vertices.empty() || tripleVolume!=3*int64_t(out.voxels))
        fail("包络外表面与占用体积不符，请更改网格或时间范围。");
}

// 四个侧面落在同一条棱、两个体块只在一点相接时，三角网格虽闭合但不构成二维流形。
// 按顶点周围八个体素的占用掩码识别这两种情况。用户请求封合时只补空格，绝不削去原占用区域。
using Cell=std::array<int,3>;
bool occupied(const Rows& rows,const Cell& c) {
    auto r=rows.find({c[2],c[1]});
    if(r==rows.end())return false;
    const auto& line=r->second;
    auto x=std::lower_bound(line.begin(),line.end(),c[0],[](const Span& span,int p){return span.second<=p;});
    return x!=line.end() && x->first<=c[0];
}
void gridContacts(const Rows& rows,SweepResult& out,std::set<Cell>* extra,const GeometryProgress& progress){
    out.edgeContacts=0;out.cornerContacts=0;out.contacts.clear();
    size_t counter=0;
    for(const auto& p:out.vertices){
        if(counter++%8192==0)checkProgress(progress,93);
        const auto h=out.cellMm;
        const Cell origin{int(std::lround(p[0]/h)),int(std::lround(p[1]/h)),int(std::lround(p[2]/h))};
        auto cell=[&](int mask) {
            auto c=origin;
            for(int k=0;k<3;++k)if(!(mask&(1<<k)))--c[k];
            return c;
        };
        int bits=0;
        for(int a=0;a<8;++a)if(occupied(rows,cell(a)))bits|=1<<a;
        auto has=[&](int a){return (bits&(1<<a))!=0;};
        auto add=[&](int a,int b) {
            if(!extra)return;
            auto score=[&](Cell v) {
                int shared=0;
                for(int j=0;j<3;++j)for(int d:{-1,1}){auto c=v;c[j]+=d;shared+=occupied(rows,c);}
                return shared;
            };
            extra->insert(score(cell(a))>=score(cell(b))?cell(a):cell(b));
        };
        // 每条棱只从低坐标端点判定一次。
        for(int axis=0;axis<3;++axis) {
            int i=1<<axis,j=i|(1<<((axis+1)%3)),k=i|(1<<((axis+2)%3));
            if(has(i)==has(7) && has(j)==has(k) && has(i)!=has(j)){
                ++out.edgeContacts;
                out.contacts.push_back({uint32_t(counter-1),axis});
                if(has(i))add(j,k);else add(i,7);
            }
        }
        for(int i=0;i<4;++i){
            const int diagonal=(1<<i)|(1<<(7-i));
            if(bits==diagonal || bits==(255^diagonal)){
                ++out.cornerContacts;
                out.contacts.push_back({uint32_t(counter-1),-1});
                if(bits==diagonal && extra){extra->insert(cell(i^1));extra->insert(cell(i^3));}
                if(bits!=diagonal)add(i,7-i);
                break;
            }
        }
    }
}
void prepareSurface(Rows& rows,SweepResult& out,bool close,const GeometryProgress& progress) {
    for(int pass=0;pass<40;++pass){
        out.voxels=0;out.quads.clear();out.vertices.clear();
        for(const auto& row:rows)for(auto span:row.second)out.voxels+=size_t(span.second-span.first);
        exterior(rows,out,progress);
        std::set<Cell> additions;
        gridContacts(rows,out,close?&additions:nullptr,progress);
        if(additions.empty())return;
        if((out.filledCells+=additions.size())>100000)limit();
        for(const auto& c:additions)mergeRow(rows,{c[2],c[1]},{{c[0],c[0]+1}});
    }
    fail("网格边角封合未收敛，请减小网格尺寸。");
}
}
bool restoreMotionSweep(SweepResult& out,bool makeSolid,QString& error,const GeometryProgress& progress) {
    // 输入块和姿态可供重试。失败时不向视口、校验或导出交付上次的体积与半成品。
    auto reset=[&] {
        out.shape.Nullify();out.quads.clear();out.vertices.clear();out.contacts.clear();
        out.edgeContacts=out.cornerContacts=out.voxels=out.boxes=0;out.volumeMm3=0.;
    };
    reset();error.clear();
    try {
        const double h=out.cellMm;
        if(!(h>=.001 && h<=1.e6) || out.blocks.empty() || out.blocks.size()>6000)
            fail("包络尺寸或网格块数量无效。");
        checkProgress(progress,0);
        Rows path;
        uint64_t count=0,lines=0;
        for(size_t i=0;i<out.blocks.size();++i) {
            const auto& b=out.blocks[i];
            for(int v:b)if(v<-100001000 || v>100001000)limit();
            for(int j=0;j<6;j+=2)if(b[j]>=b[j+1])fail("包络块的边界无效。");
            const uint64_t area=uint64_t(b[3]-b[2])*(b[5]-b[4]);
            // 每个非空行至少有两个端面，超过此上限必定无法生成外表面。
            if(area>750000 || (lines+=area)>15000000)limit();
            if((count+=uint64_t(b[1]-b[0])*area)>100000000ULL)limit();
            for(int z=b[4];z<b[5];++z)for(int y=b[2];y<b[3];++y) {
                path[{z,y}].emplace_back(b[0],b[1]);
                if(path.size()>750000)limit();
            }
            if(i%32==0 || area>=8192)checkProgress(progress,int(28*(i+1)/out.blocks.size()));
        }
        uint64_t cells=0;
        size_t n=0;
        for(auto& row:path) {
            compress(row.second);
            for(const auto& span:row.second)cells+=uint64_t(span.second-span.first);
            if(++n%8192==0)checkProgress(progress,28+int(12*n/path.size()));
        }
        if(cells!=count)fail("包络块存在重叠，请根据原始运动结果重新生成包络。");
        out.voxels=size_t(cells);out.boxes=out.blocks.size();out.volumeMm3=cells*h*h*h;
        exterior(path,out,[&](int){return !progress || progress(45);});
        gridContacts(path,out,nullptr,[&](int){return !progress || progress(65);});
        if(makeSolid) {
            BRep_Builder builder;
            TopoDS_Compound compound;
            builder.MakeCompound(compound);
            for(size_t i=0;i<out.blocks.size();++i) {
                if(i%16==0)checkProgress(progress,70+int(29*i/out.blocks.size()));
                const auto& b=out.blocks[i];
                builder.Add(compound,BRepPrimAPI_MakeBox(gp_Pnt(b[0]*h,b[2]*h,b[4]*h),
                                                         gp_Pnt(b[1]*h,b[3]*h,b[5]*h)).Shape());
            }
            out.shape=compound;
        }
        checkProgress(progress,100);
        return true;
    } catch(const Standard_Failure& e){error="包络几何恢复失败。"+QString::fromUtf8(e.GetMessageString());}
      catch(const std::exception& e){error=QString::fromUtf8(e.what());}
    reset();return false;
}

bool buildMotionSweep(const TopoDS_Shape& local,const RigidResult& result,const SweepOptions& opt,
                      SweepResult& out,QString& error,const GeometryProgress& progress) {
    const std::vector<SweepSource> sources{{opt.body,local,QString("B%1").arg(opt.body)}};
    return buildMotionSweep(sources,result,opt,out,error,progress);
}

bool buildMotionSweep(const std::vector<SweepSource>& sources,const RigidResult& result,const SweepOptions& opt,
                      SweepResult& out,QString& error,const GeometryProgress& progress) {
    out={};error.clear();
    QString context;
    try {
        if(sources.empty())fail("请先选择需要生成包络的零件或运动体。");
        if(result.frames.size()<2)fail("包络需要至少两个有效结果帧。");
        const auto last=std::min(result.frames.size()-1,opt.last);
        if(opt.first>=last)fail("请选择递增的时间范围。");
        if(!(opt.cellRatio>=0. && opt.cellRatio<=1.))fail("网格边长比例无效。");
        double h=opt.cellMm;
        if(!(h>=.001 && h<=1.e6) || !(opt.safetyMm>=0 && std::isfinite(opt.safetyMm)) || opt.maxStride<1)
            fail("网格边长、安全间隙或最大帧间隔无效。");
        out.runId=result.runId;out.reference=opt.reference;
        out.safetyMm=opt.safetyMm;
        out.firstTime=result.frames[opt.first].seconds;
        out.lastTime=result.frames[last].seconds;
        out.partial=!result.complete();
        Bnd_Box obstacleBounds;
        out.checked=!opt.obstacle.IsNull();
        if(out.checked)obstacleBounds=bounds(opt.obstacle);
        Rows rows;
        size_t imprecise=0,work=0,triangleOps=0;
        std::vector<Pose> refs;
        for(size_t i=opt.first;i<=last;++i) {
            if(i>opt.first && (!(result.frames[i].seconds>result.frames[i-1].seconds) ||
                !std::isfinite(result.frames[i].seconds-result.frames[i-1].seconds))) fail("包络时间轴异常。");
            refs.push_back(pose(result.frames[i],opt.reference));
        }
        // 不让相对静止的底座决定运动零件的精度。仅在整段无转动且相对平移恒定时提前跳过。
        // 两端重合但中途伸缩、往返，或参照系在旋转的情形仍由后续运动上界检查处理。
        const auto sameOrientation=[](const Pose& a,const Pose& b){
            const double s=a.q.Dot(b.q)<0.?-1.:1.;
            return a.q.X()==s*b.q.X() && a.q.Y()==s*b.q.Y() &&
                   a.q.Z()==s*b.q.Z() && a.q.W()==s*b.q.W();
        };
        std::vector<bool> stationary(sources.size(),false);
        double extent=0.;
        bool participating=false;
        for(size_t n=0;n<sources.size();++n){
            const auto& item=sources[n];
            context=(item.name.isEmpty()?QString("B%1").arg(item.body):item.name)+"  ";
            if(item.body<0 || item.body==opt.reference)fail("请选择不同的运动体和参考系。");
            checkProgress(progress,0);
            if(opt.skipStationary){
                const auto initial=pose(result.frames[opt.first],item.body);
                const auto offset=initial.center-refs.front().center;
                bool fixed=true;
                for(size_t j=1;j<refs.size();++j){
                    if((j&1023)==0)checkProgress(progress,0);
                    const auto current=pose(result.frames[opt.first+j],item.body);
                    if(!sameOrientation(initial,current) || !sameOrientation(refs.front(),refs[j]) ||
                       (current.center-refs[j].center-offset).Modulus()>1.e-9){fixed=false;break;}
                }
                if(fixed){stationary[n]=true;continue;}
            }
            participating=true;
            if(opt.cellRatio>0.){
                const auto box=bounds(item.local);
                double x,y,z,X,Y,Z;
                box.Get(x,y,z,X,Y,Z);
                extent=std::max({extent,X-x,Y-y,Z-z});
            }
        }
        context.clear();
        if(!participating)fail("没有相对运动的源零件。请更换参考系或结果区间。");
        if(opt.cellRatio>0.)h=std::max(.001,std::round(1000.*extent*opt.cellRatio)/1000.);
        if(!(h>=.001 && h<=1.e6))fail("自动换算的网格边长无效，请指定尺寸。");
        out.cellMm=h;out.chordMm=.05*h;
        for(size_t sourceId=0;sourceId<sources.size();++sourceId) {
            const auto& item=sources[sourceId];
            const auto name=item.name.isEmpty()?QString("B%1").arg(item.body):item.name;
            context=name+"  ";
            if(stationary[sourceId]){out.skipped<<name+"（相对静止）";continue;}
            if(item.body<0 || item.body==opt.reference) fail("请选择不同的运动体和参考系。");
            auto tick=[&](int n){
                return !progress || progress(int((73.*sourceId+n)/sources.size()));
            };
            checkProgress(tick,0);
            double radius=0;
            const auto triangles=discretize(item.local,out.chordMm,radius,tick);
            radius+=out.chordMm;
            const auto sourceBounds=bounds(item.local);
            std::vector<Pose> moving;
            std::vector<double> travel{0.};
            bool constant=true;
            for(size_t i=0;i<refs.size();++i) {
                moving.push_back(pose(result.frames[opt.first+i],item.body));
                if(!i)continue;
                const auto& a=moving[i-1];const auto& b=moving[i];
                const auto& p=refs[i-1];const auto& q=refs[i];
                const auto u=a.center-p.center,v=b.center-q.center;
                const double bound=(u-v).Modulus()+angle(a,b)*radius+angle(p,q)*(radius+std::max(u.Modulus(),v.Modulus()));
                if(!(bound<=h*20000.))limit();
                travel.push_back(travel.back()+bound);
                if(bound>1.e-9)constant=false;
            }
            if(opt.skipStationary && constant) {out.skipped<<name+"（相对静止）";continue;}
            out.included<<name;
            // 依据各相邻原始帧的相对运动上界合并，不用两端的直线距离代替总路程。
            // 大位移区间保留原始帧并按线性平移和四元数短弧细分，急转及折返不会丢失。
            for(size_t left=0;left+1<moving.size();) {
                size_t right=left+1;
                if(!out.checked)while(right+1<moving.size() && right-left<size_t(opt.maxStride) &&
                       travel[right+1]-travel[left]<=h)++right;
                const double distance=travel[right]-travel[left];
                out.skippedFrames+=right-left-1;
                const auto& a=moving[left];const auto& b=moving[right];
                const auto& p=refs[left];const auto& q=refs[right];
                const double t0=result.frames[opt.first+left].seconds,t1=result.frames[opt.first+right].seconds;
                const int n=std::max(1,int(std::ceil(distance/h)));
                out.stepBoundMm=std::max(out.stepBoundMm,distance/n);
                for(int j=!left?0:1;j<=n;++j) {
                    const double f=double(j)/n;
                    auto transform=between(p,q,f).Inverted()*between(a,b,f);
                    const auto tr=transform.TranslationPart();
                    const auto quat=transform.GetRotation();
                    if(++out.poses>150000 || (triangleOps+=triangles.size())>150000000)limit();
                    const auto time=j==0?t0:j==n?t1:t0+f*(t1-t0);
                    const auto start=opt.first+(j==n?right:left);
                    const auto end=opt.first+(j==0?left:right);
                    out.samples.push_back({item.body,start,end,time,{tr.X(),tr.Y(),tr.Z()},
                        {quat.W(),quat.X(),quat.Y(),quat.Z()},j!=0 && j!=n});
                    checkProgress(tick,3+int(70.*(left+f*(right-left))/(moving.size()-1)));
                    Raster raster;
                    for(const auto& tri:triangles) {
                        Triangle t=tri;
                        for(auto& pt:t){transform.Transforms(pt);pt.Divide(h);}
                        raster.triangle(t);
                    }
                    if((work+=raster.operations)>300000000)limit();
                    raster.append(rows,imprecise);
                    if(out.checked && (!out.intersection || time<out.witnessTime) &&
                       !sourceBounds.Transformed(transform).IsOut(obstacleBounds)) {
                        const auto moved=item.local.Moved(TopLoc_Location(transform));
                        if(commonVolume(moved,opt.obstacle)) {
                            out.witnessTime=time;out.witnessBody=item.body;out.intersection=true;
                        }
                    }
                }
                left=right;
            }
        }
        context.clear();
        if(out.included.isEmpty())fail("没有相对运动的源零件。请更换参考系或结果区间。");
        // 最近补采姿态相对运动误差上界为相邻补采距离的一半。网格化还包含外包单元误差。
        auto padded=expand(rows,(out.chordMm+opt.safetyMm+out.stepBoundMm*.5)/h,progress);
        prepareSurface(padded,out,opt.closeContacts,[&](int p){
            return !progress || progress(77+(p>=93?4:2));
        });
        auto parts=boxes(padded);
        out.boxes=parts.size();
        if(parts.empty()) fail("未生成有效占用体。");
        if(parts.size()>6000) limit();
        BRep_Builder builder;
        TopoDS_Compound compound;
        builder.MakeCompound(compound);
        for(size_t i=0;i<parts.size();++i) {
            if(i%8==0) checkProgress(progress,82+int(15*i/parts.size()));
            auto& b=parts[i];
            out.blocks.push_back({b.x0,b.x1,b.y0,b.y1,b.z0,b.z1});
            auto box=BRepPrimAPI_MakeBox(gp_Pnt(b.x0*h,b.y0*h,b.z0*h),
                                         gp_Pnt(b.x1*h,b.y1*h,b.z1*h)).Shape();
            if(out.checked && !out.possible && !bounds(box).IsOut(obstacleBounds) && commonVolume(box,opt.obstacle))
                out.possible=true;
            builder.Add(compound,box);
        }
        if(out.intersection && !out.possible) fail("实体干涉未被包络覆盖，请细化几何后重试。");
        if(!BRepCheck_Analyzer(compound).IsValid()) fail("包络实体拓扑校验失败。");
        out.volumeMm3=out.voxels*h*h*h;
        checkProgress(progress,98);
        out.shape=compound;
        out.notes=QString("%1 · %2 至 %3 s，%4 个姿态，网格 %5 mm，间隙 %6 mm，%7 个互不重叠的实体块。")
            .arg(out.partial?"部分时程近似包络":"近似包络").arg(out.firstTime,0,'g',8).arg(out.lastTime,0,'g',8)
            .arg(out.poses).arg(h).arg(opt.safetyMm).arg(parts.size());
        out.notes+=QString("补采步内位移上界 %1 mm，弦高设定 %2 mm。").arg(out.stepBoundMm,0,'g',5).arg(out.chordMm);
        out.notes+=QString("占用体积 %1 mm³，外表面 %2 个三角形。").arg(out.volumeMm3,0,'g',8).arg(out.quads.size()*2);
        if(out.edgeContacts || out.cornerContacts)
            out.notes+=QString("外表面有 %1 条多面共边及 %2 个角接触点。可勾选封合边角重新生成。").arg(out.edgeContacts).arg(out.cornerContacts);
        if(out.filledCells)out.notes+=QString("已补入 %1 个网格，封合点、棱接触。").arg(out.filledCells);
        if(out.skippedFrames)out.notes+=QString("已合并 %1 帧，按原轨迹长度上界保留余量。").arg(out.skippedFrames);
        if(!out.skipped.isEmpty())out.notes+="跳过 "+out.skipped.join("、")+"。";
        if(imprecise) out.notes+=QString("%1 条退化截线按外边界填充。").arg(imprecise);
        if(out.checked) {
            if(out.intersection) out.notes+=QString("在 %1 s 的插值姿态确认实体相交。").arg(out.witnessTime,0,'g',9);
            else if(out.possible) out.notes+="近似包络与参考体相交，采样姿态未确认实体相交。";
            else out.notes+="本次近似包络未检出与参考体的体积相交。";
        }
        checkProgress(progress,100);
        return true;
    } catch(const Standard_Failure& ex) {error="几何计算失败。"+QString::fromUtf8(ex.GetMessageString());}
    catch(const std::exception& ex) {error=QString::fromUtf8(ex.what());}
    error=context+error;out={};return false;
}

// 与刚体包络共用格点、边角封合、外表面和实体块构造。先在每个时段
// 估计参考系内任一节点的最大路程，再按网格尺寸限制帧间外扩量。
bool buildCableSweep(const MotionOcc::RigidResult& result,const MotionOcc::NativeMotionDocument& document,
                     int cable,const SweepOptions& opt,SweepResult& out,QString& error,
                     const GeometryProgress& progress) {
    out={};
    error.clear();
    try {
        checkProgress(progress,0);
        if (result.frames.size()<2 || opt.first>=result.frames.size()-1 || opt.first>=opt.last)
            fail("线缆包络需要至少两个连续结果帧。");
        if (!opt.obstacle.IsNull()) fail("线缆与零件的间隙请在线缆检查中复核。");
        MotionOcc::CableStudy::Path path;
        if (!MotionOcc::CableStudy::readPath(result,document,cable,path,error)) return false;
        const size_t last=std::min(result.frames.size()-1,opt.last);
        const double diameter=path.diameter();
        const double h=opt.cellRatio>0.?diameter*opt.cellRatio:opt.cellMm;
        if (!(opt.cellRatio>=0. && opt.cellRatio<=1. && h>=.001 && h<=1.e6 && std::isfinite(h)
              && opt.safetyMm>=0. && std::isfinite(opt.safetyMm)))
            fail("请检查网格边长和安全间隙。网格边长不能小于 0.001 mm。");
        const double radius=diameter*.5+opt.safetyMm;
        const auto count=path.frames.front().points.size();
        if (count<2 || count>1200000/(last-opt.first)) limit();
        out.reference=opt.reference;
        out.runId=result.runId;
        out.partial=!result.complete();
        out.safetyMm=opt.safetyMm;
        out.cellMm=h;
        out.firstTime=result.frames[opt.first].seconds;
        out.lastTime=result.frames[last].seconds;
        out.cableId=cable;
        out.cableDiameterMm=diameter;
        out.cableCircumscribed=path.circumscribed;
        out.cableVisualDiameterMm=path.visualMm;
        out.included<<path.name;
        Rows rows;
        size_t budget=32000000;
        size_t spans=0;
        int stage=1;
        const auto add=[&](int z,int y,int start,int end) {
            if (end-start>1000000 || rows.size()>500000 || spans>2000000) return false;
            auto& row=rows[{z,y}];
            const auto it=std::lower_bound(row.begin(),row.end(),start,
                     [](const Span& item,int i) {return item.second<i;});
            if (it==row.end() || it->first>end) {
                row.insert(it,{start,end});++spans;
            } else {
                it->first=std::min(it->first,start);
                it->second=std::max(it->second,end);
                auto next=it+1;
                while (next!=row.end() && next->first<=it->second) {
                    it->second=std::max(it->second,next->second);
                    ++next;--spans;
                }
                if (next!=it+1) row.erase(it+1,next);
            }
            return true;
        };
        for (size_t i=opt.first;i<last;++i) {
            stage=2+int(70*(i-opt.first)/(last-opt.first));
            checkProgress(progress,stage);
            const auto& a=path.frames[i];
            const auto& b=path.frames[i+1];
            const auto fr=pose(result.frames[i],opt.reference),to=pose(result.frames[i+1],opt.reference);
            // 对最短弧和单位化四元数插值均适用的角速率上界 4 tan(θ/4)。
            const double sign=fr.q.Dot(to.q)<0.?-1.:1.;
            const auto sq=[](double x){return x*x;};
            const double diff=sq(fr.q.X()-sign*to.q.X())+sq(fr.q.Y()-sign*to.q.Y())+
                              sq(fr.q.Z()-sign*to.q.Z())+sq(fr.q.W()-sign*to.q.W());
            const double omega=4.*std::sqrt(diff/(4.-diff));
            double bound=0.;
            if (a.points.size()!=count || b.points.size()!=count) fail("前后帧的线缆节点数不同。");
            for (size_t j=0;j<count;++j) {
                const auto& p=a.points[j];const auto& q=b.points[j];
                const auto u=Vec(p[0],p[1],p[2])-fr.center;
                const auto v=Vec(q[0],q[1],q[2])-to.center;
                const double speed=(v-u).Modulus()+omega*std::max(u.Modulus(),v.Modulus());
                if (!std::isfinite(speed)) fail("参考系内的线缆位置无效。");
                bound=std::max(bound,speed);
            }
            // 相邻节点间按线性插值，任一点的位移也不超过节点上界。
            // 每个子区间取中点，加半程余量，因此任何时刻到最近采样位置不超过 h/4。
            if (bound/h>75000.) limit();
            const int steps=std::max(1,int(std::ceil(2.*bound/h)));
            if (out.cableSamples.size()+steps>std::min<size_t>(150000,1200000/count)) limit();
            const double margin=.5*bound/steps;
            out.stepBoundMm=std::max(out.stepBoundMm,2.*margin);
            for (int k=0;k<steps;++k) {
                const double t=(k+.5)/steps;
                const auto tr=between(fr,to,t).Inverted();
                CableSweepSample sample;
                sample.first=i;sample.last=i+1;sample.paddingMm=margin;
                sample.seconds=a.seconds+t*(b.seconds-a.seconds);
                sample.nodes.reserve(count);
                CableEnvelopeGrid::Point prev{};
                for (size_t j=0;j<count;++j) {
                    if (!(j%32)) checkProgress(progress,stage);
                    const auto& p=a.points[j];const auto& q=b.points[j];
                    gp_Pnt at(p[0]+t*(q[0]-p[0]),p[1]+t*(q[1]-p[1]),p[2]+t*(q[2]-p[2]));
                    at.Transform(tr);
                    sample.nodes.push_back({at.X(),at.Y(),at.Z()});
                    const CableEnvelopeGrid::Point node{at.X()/h,at.Y()/h,at.Z()/h};
                    if (j && !CableEnvelopeGrid::rasterize(prev,node,(radius+margin)/h,budget,add)) limit();
                    prev=node;
                }
                out.cableSamples.emplace_back(std::move(sample));
            }
        }
        out.poses=out.cableSamples.size();
        size_t occupiedCount=0;
        for (const auto& row:rows) for (const auto& span:row.second)
            if ((occupiedCount+=size_t(span.second-span.first))>95000000) limit();
        if (rows.empty()) fail("未能生成线缆包络，请检查截面尺寸和坐标。");
        checkProgress(progress,74);
        prepareSurface(rows,out,opt.closeContacts,[&](int value) {
            return !progress || progress(value>=93?79:77);
        });
        const auto solids=boxes(rows);
        if (solids.empty() || solids.size()>6000) limit();
        BRep_Builder builder;
        TopoDS_Compound compound;
        builder.MakeCompound(compound);
        size_t total=0;
        for (size_t i=0;i<solids.size();++i) {
            if (!(i%8)) checkProgress(progress,81+int(15*i/solids.size()));
            const auto& b=solids[i];
            out.blocks.push_back({b.x0,b.x1,b.y0,b.y1,b.z0,b.z1});
            total+=size_t(b.x1-b.x0)*(b.y1-b.y0)*(b.z1-b.z0);
            auto shape=BRepPrimAPI_MakeBox(gp_Pnt(b.x0*h,b.y0*h,b.z0*h),
                                         gp_Pnt(b.x1*h,b.y1*h,b.z1*h)).Shape();
            builder.Add(compound,shape);
        }
        checkProgress(progress,97);
        if (total!=out.voxels || !BRepCheck_Analyzer(compound).IsValid()) fail("线缆包络体积或拓扑校验失败。");
        out.shape=compound;
        out.boxes=solids.size();
        out.volumeMm3=out.voxels*h*h*h;
        out.notes=QString("%1 · %2，%3 至 %4 s，%5 次采样。")
            .arg(out.partial?"部分时程线缆包络":"线缆包络",path.name)
            .arg(out.firstTime,0,'g',9).arg(out.lastTime,0,'g',9).arg(out.poses);
        out.notes+=QString("%1 %2 mm，安全间隙 %3 mm，网格边长 %4 mm。")
            .arg(path.specified()?"指定检查外径":path.circumscribed?"矩形外接圆直径":"外径").arg(diameter,0,'g',8).arg(opt.safetyMm,0,'g',8).arg(h,0,'g',8);
        out.notes+=QString("节点按保存帧线性插值，参考系按最短弧转动。每个子区间取中点，最大补偿 %1 mm。")
            .arg(.5*out.stepBoundMm,0,'g',8);
        out.notes+=QString("沿中心线折线扫圆球，端部为半球。相交网格整格计入，含 %1 个实体块，体积 %2 mm³。")
            .arg(out.boxes).arg(out.volumeMm3,0,'g',9);
        if (out.filledCells) out.notes+=QString("已封合边角，补入 %1 格。").arg(out.filledCells);
        checkProgress(progress,100);
        return true;
    } catch(const Standard_Failure& ex) {error="几何计算失败。"+QString::fromUtf8(ex.GetMessageString());}
    catch(const std::exception& ex) {error=QString::fromUtf8(ex.what());}
    out={};return false;
}
}
