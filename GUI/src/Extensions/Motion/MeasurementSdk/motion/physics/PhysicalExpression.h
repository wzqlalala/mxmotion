// 带量纲的物理表达式。编译时绑定对象及单位，试算时只读取当前状态。
// 引擎内部以 mm、kg、s、rad、mN 为基准，界面通过输入及输出单位显式换算。
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cctype>
#include <locale>
#include <sstream>
#include <memory>
#include <functional>
#include <map>
#include <stdexcept>
#include <string>
#include <vector>

namespace motion {
namespace measure {

struct Dimension {
    int length = 0, mass = 0, time = 0, angle = 0, current = 0;
    static int checked(int n) {
        if (n < -512 || n > 512) throw std::invalid_argument("dimension exponent too large");
        return n;
    }
    bool operator==(const Dimension& b) const {
        return length == b.length && mass == b.mass && time == b.time && angle == b.angle && current == b.current;
    }
    Dimension operator+(const Dimension& b) const {
        return {checked(length+b.length), checked(mass+b.mass), checked(time+b.time),
                checked(angle+b.angle), checked(current+b.current)};
    }
    Dimension operator-(const Dimension& b) const {
        return {checked(length-b.length), checked(mass-b.mass), checked(time-b.time),
                checked(angle-b.angle), checked(current-b.current)};
    }
    Dimension scaled(int k) const { return {checked(length*k), checked(mass*k), checked(time*k),
                checked(angle*k), checked(current*k)}; }
};

struct Unit {
    Dimension dim;
    double scale = 1;
    // 只说明推导出的量纲，换算比例仍由 parse 处理。合力和力矩不能只按单位前缀互换。
    static std::string symbol(const Dimension& dim) {
        for (const auto* name: {"1","mm","kg","s","deg","A","mm/s","mm/s^2","deg/s","deg/s^2",
                "N","N*m","Pa","mm^2","mm^3","kg/m^3","L/min","N/mm","N*s/mm","N*m/deg",
                "N*m*s/deg","kg*m^2","W","V","Ohm","Hz","C","F","H"})
            if (parse(name).dim==dim) return name;
        std::string out;
        const char* base[]={"mm","kg","s","rad","A"};
        const int exponents[]={dim.length,dim.mass,dim.time,dim.angle,dim.current};
        for(int i=0;i<5;++i) {
            if(!exponents[i]) continue;
            if(!out.empty()) out+="*";
            out+=base[i];
            if(exponents[i]!=1) out+="^"+std::to_string(exponents[i]);
        }
        return out;
    }
    static Unit parse(std::string name) {
        static const std::map<std::string,Unit> known{
            {"1",{{},1}}, {"mm",{{1},1}}, {"cm",{{1},10}}, {"m",{{1},1000}}, {"in",{{1},25.4}},
            {"um",{{1},.001}}, {"kg",{{0,1},1}}, {"g",{{0,1},.001}}, {"s",{{0,0,1},1}},
            {"ms",{{0,0,1},.001}}, {"min",{{0,0,1},60}}, {"Hz",{{0,0,-1},1}},
            {"rad",{{0,0,0,1},1}}, {"deg",{{0,0,0,1},.01745329251994329577}},
            {"rpm",{{0,0,-1,1},.10471975511965977462}},
            {"mN",{{1,1,-2},1}}, {"N",{{1,1,-2},1000}}, {"kN",{{1,1,-2},1e6}},
            {"Pa",{{-1,1,-2},.001}}, {"kPa",{{-1,1,-2},1}}, {"MPa",{{-1,1,-2},1000}},
            {"bar",{{-1,1,-2},100}}, {"J",{{2,1,-2},1e6}}, {"W",{{2,1,-3},1e6}},
            {"A",{{0,0,0,0,1},1}}, {"mA",{{0,0,0,0,1},.001}}, {"V",{{2,1,-3,0,-1},1e6}},
            {"mV",{{2,1,-3,0,-1},1000}}, {"Ohm",{{2,1,-3,0,-2},1e6}}, {"kW",{{2,1,-3},1e9}},
            {"F",{{-2,-1,4,0,2},1e-6}}, {"H",{{2,1,-2,0,-2},1e6}}, {"C",{{0,0,1,0,1},1}},
            {"L",{{3},1e6}}, {"mL",{{3},1e3}}, {"uL",{{3},1}}, {"%",{{},.01}},
            {"km",{{1},1e6}}, {"ft",{{1},304.8}}, {"h",{{0,0,1},3600}}, {"us",{{0,0,1},1e-6}},
            {"kHz",{{0,0,-1},1000}}, {"rev",{{0,0,0,1},6.28318530717958647693}},
            {"r",{{0,0,0,1},6.28318530717958647693}}, {"uH",{{2,1,-2,0,-2},1}},
            {"GPa",{{-1,1,-2},1e6}}, {"psi",{{-1,1,-2},6.89475729316836}},
            {"kgf",{{1,1,-2},9806.65}}, {"lbf",{{1,1,-2},4448.2216152605}},
            {"kV",{{2,1,-3,0,-1},1e9}}, {"uA",{{0,0,0,0,1},1e-6}},
            {"kOhm",{{2,1,-3,0,-2},1e9}}, {"mH",{{2,1,-2,0,-2},1000}},
            {"uF",{{-2,-1,4,0,2},1.e-12}}, {"mF",{{-2,-1,4,0,2},1.e-9}}
        };
        for (const auto& p : {std::make_pair("·","*"),std::make_pair("⋅","*"),std::make_pair("×","*"),
                               std::make_pair("⁻¹","^-1"),std::make_pair("⁻²","^-2"),std::make_pair("⁻³","^-3"),
                               std::make_pair("⁻⁴","^-4"),std::make_pair("⁻⁵","^-5"),std::make_pair("⁻⁶","^-6"),
                               std::make_pair("−","-"),std::make_pair("²","^2"),std::make_pair("³","^3"),
                               std::make_pair("⁴","^4"),std::make_pair("⁵","^5"),std::make_pair("⁶","^6"),
                               std::make_pair("°","deg"),std::make_pair("μ","u"),std::make_pair("µ","u"),std::make_pair("Ω","Ohm")}) {
            size_t i = 0;
            while ((i = name.find(p.first,i)) != std::string::npos)
                name.replace(i, std::string(p.first).size(), p.second);
        }
        name.erase(std::remove_if(name.begin(),name.end(),[](unsigned char c){ return std::isspace(c); }),name.end());
        if (name.empty()) return {};
        Unit result;
        size_t start = 0;
        int sign = 1;
        std::vector<int> group;
        int groupSign=1;
        for (;;) {
            while(start<name.size() && name[start]=='(') {
                if(group.size()>=32) throw std::invalid_argument("invalid unit group: "+name);
                group.push_back(groupSign);
                groupSign*=sign;
                sign=1;
                ++start;
            }
            auto end = name.find_first_of("*/()", start);
            auto term = name.substr(start,end-start);
            if(term.empty()) throw std::invalid_argument("invalid unit group: "+name);
            int power = sign*groupSign;
            auto exp = term.find('^');
            if (exp != std::string::npos) {
                const auto n = term.substr(exp+1);
                // 允许 s^-1、m^-3 等倒数量纲，保留每个因子的指数范围。
                const bool signedPower=n.size()==2 && (n.front()=='-' || n.front()=='+');
                if ((!signedPower && n.size()!=1) || n.back()<'1' || n.back()>'6')
                    throw std::invalid_argument("invalid unit exponent: " + name);
                power *= (n.back()-'0') * (n.front()=='-'?-1:1);
                term.resize(exp);
            }
            auto it = known.find(term);
            if (it == known.end()) throw std::invalid_argument("unknown unit: " + term);
            result.dim = result.dim + it->second.dim.scaled(power);
            result.scale *= std::pow(it->second.scale,power);
            if (!(result.scale>0) || !std::isfinite(result.scale)) throw std::domain_error("invalid unit scale");
            while(end<name.size() && name[end]==')') {
                if(group.empty()) throw std::invalid_argument("invalid unit group: "+name);
                groupSign=group.back();
                group.pop_back();
                ++end;
            }
            if(end==std::string::npos || end==name.size()) {
                if(!group.empty()) throw std::invalid_argument("invalid unit group: "+name);
                return result;
            }
            if(name[end]!='/' && name[end]!='*') throw std::invalid_argument("invalid unit group: "+name);
            sign = name[end]=='/' ? -1 : 1;
            start = end+1;
        }
    }
};

inline double convert(double value, const Unit& source, const Unit& target) {
    if (!(source.dim == target.dim)) throw std::invalid_argument("incompatible units");
    double result = value * (source.scale / target.scale);
    if (!std::isfinite(result)) throw std::domain_error("non-finite conversion");
    return result;
}

// 变量在模型上下文中解析一次。回调应只读，不能在求解迭代中修改状态。
class PhysicalExpression {
  public:
    using Reader = std::function<double(double)>;
    struct Binding {
        std::string unit;
        Reader read;
    };
    using Resolver = std::function<Binding(const std::string&)>;
    // 初值是按其自身标注的单位换算到内核单位后的数值。绑定方按目标量纲校核。
    using HistoryResolver = std::function<Binding(const std::string&, const Dimension&, double, bool)>;

    PhysicalExpression(const std::string& expression, const std::string& outputUnit, const Resolver& resolve,
                       const HistoryResolver& history = {}) {
        Parser parser(expression, resolve, history);
        auto root = parser.parse();
        auto target = Unit::parse(outputUnit);
        if (!root.zero && !(root.dim == target.dim))
            throw std::invalid_argument("output dimension mismatch: " + (outputUnit.empty()?std::string("1"):outputUnit) +
                                        " <- "+Unit::symbol(root.dim));
        scale = target.scale;
        evaluate = std::move(root.fn);
    }
    double operator()(double time_s) const {
        if (!std::isfinite(time_s)) throw std::domain_error("non-finite time");
        const double result = evaluate(time_s)/scale;
        if (!std::isfinite(result)) throw std::domain_error("non-finite expression result");
        return result;
    }

  private:
    Reader evaluate;
    double scale = 1;
    struct Node {
        Dimension dim;
        Reader fn;
        bool zero = false; // 无单位的字面量零，便于书写 max(0, 行程)
    };
    class Parser {
      public:
        Parser(const std::string& source, const Resolver& resolver, const HistoryResolver& history)
            : src(source), resolve(resolver), previous(history) {}
        Node parse() {
            if (src.size() > 2*1024*1024) fail("expression too long");
            auto result = sum();
            space();
            if (pos != src.size()) fail("unexpected character");
            return result;
        }
      private:
        const std::string& src;
        const Resolver& resolve;
        const HistoryResolver& previous;
        size_t pos = 0;
        size_t count = 0;
        int depth = 0;
        [[noreturn]] void fail(const std::string& reason) const {
            throw std::invalid_argument(reason + " @" + std::to_string(pos+1));
        }
        void space() { while (pos<src.size() && std::isspace((unsigned char)src[pos])) ++pos; }
        bool take(char c) {
            space();
            if (pos==src.size() || src[pos]!=c) return false;
            ++pos;
            return true;
        }
        void want(char c) { if (!take(c)) fail(std::string("expected ") + c); }
        Dimension same(const Node& a, const Node& b) const {
            if (!a.zero && !b.zero && !(a.dim == b.dim))
                fail("dimension mismatch: "+Unit::symbol(a.dim)+" != "+Unit::symbol(b.dim));
            return a.zero ? b.dim : a.dim;
        }
        static double finite(double x) {
            if (!std::isfinite(x)) throw std::domain_error("non-finite operand");
            return x;
        }
        Node sum() {
            Node a = product();
            for (;;) {
                bool plus = take('+');
                if (!plus && !take('-')) return a;
                auto b = product();
                auto dim = same(a,b);
                a = {dim, [u=std::move(a.fn),v=std::move(b.fn),plus](double t) {
                    return finite(u(t) + (plus ? v(t) : -v(t)));
                }};
            }
        }
        Node product() {
            Node a = factor();
            for (;;) {
                bool mul = take('*');
                if (!mul && !take('/')) return a;
                auto b = factor();
                auto dim = mul ? a.dim+b.dim : a.dim-b.dim;
                a = {dim, [u=std::move(a.fn),v=std::move(b.fn),mul](double t) {
                    const double x = u(t), y = v(t);
                    if (!mul && y == 0) throw std::domain_error("division by zero");
                    return finite(mul ? x*y : x/y);
                }};
            }
        }
        Node factor() {
            if (++count > 512 || ++depth > 48) fail("expression complexity limit");
            bool negative = take('-');
            if (!negative) take('+');
            Node a = primary();
            if (take('^')) {
                const int sign = take('-') ? -1 : 1;
                space();
                if (pos >= src.size() || src[pos]<'0' || src[pos]>'8') fail("integer power 0..8 required");
                const int power = sign * (src[pos++]-'0');
                a = {a.dim.scaled(power), [u=std::move(a.fn),power](double t) {
                    return finite(std::pow(u(t),power));
                }};
            }
            if (negative) a.fn = [u=std::move(a.fn)](double t){return -u(t);};
            --depth;
            return a;
        }
        // 按十进制和小数点读取，避免系统地区设置改变逗号分隔的函数实参。
        double number(bool signedValue=false) {
            space();
            const size_t begin = pos;
            if (signedValue && pos<src.size() && (src[pos]=='-' || src[pos]=='+')) ++pos;
            auto digits = [&]() {
                size_t old = pos;
                while (pos<src.size() && src[pos]>='0' && src[pos]<='9') ++pos;
                return old!=pos;
            };
            bool hasDigits=digits();
            if (pos<src.size() && src[pos]=='.') { ++pos; hasDigits=digits() || hasDigits; }
            if (!hasDigits) fail("invalid number");
            if (pos<src.size() && (src[pos]=='e' || src[pos]=='E')) {
                ++pos;
                if (pos<src.size() && (src[pos]=='-' || src[pos]=='+')) ++pos;
                if (!digits()) fail("invalid number");
            }
            if (pos-begin>64) fail("invalid number");
            std::istringstream stream(src.substr(begin,pos-begin));
            stream.imbue(std::locale::classic());
            double v;
            if (!(stream>>v) || !std::isfinite(v)) fail("invalid number");
            return v;
        }
        std::string unitName() {
            const auto closing=src.find(']',pos);
            if (closing==std::string::npos || closing==pos || closing-pos>128) fail("missing unit");
            auto name=src.substr(pos,closing-pos);
            pos=closing+1;
            return name;
        }
        Node variable(const std::string& name, Binding binding) {
            if (!binding.read) fail("unknown variable " + name);
            auto spec = Unit::parse(binding.unit);
            return {spec.dim,[fn=std::move(binding.read),spec](double t){return finite(fn(t)*spec.scale);}};
        }
        Node lag() {
            if (!previous) fail("history unavailable");
            space();
            const auto begin=pos;
            while (pos<src.size() && (std::isalnum((unsigned char)src[pos]) || src[pos]=='_')) ++pos;
            if (pos==begin) fail("expected variable");
            auto name=src.substr(begin,pos-begin);
            want(',');
            bool negative=take('-');
            if (!negative) take('+');
            space();
            if (pos==src.size() || (!std::isdigit((unsigned char)src[pos]) && src[pos]!='.'))
                fail("constant initial value required");
            auto initial=primary();
            want(')');
            return variable(name,previous(name,initial.dim,negative?-initial.fn(0):initial.fn(0),initial.zero));
        }
        // table_hold(x,[mm],[N],x0,y0,...), table_strict 越界报错。仅允许常量数据。
        Node table(bool hold) {
            auto x=sum();
            want(','); want('[');
            const Unit ux=Unit::parse(unitName());
            want(','); want('[');
            const Unit uy=Unit::parse(unitName());
            if (!x.zero && !(ux.dim==x.dim)) fail("dimension mismatch: "+Unit::symbol(x.dim)+" != "+Unit::symbol(ux.dim));
            using Row=std::pair<double,double>;
            auto rows=std::make_shared<std::vector<Row>>();
            while (take(',')) {
                if (rows->size()>=32768) fail("too many table rows");
                const double xx=finite(number(true)*ux.scale);
                want(',');
                const double yy=finite(number(true)*uy.scale);
                if (!rows->empty() && (!(xx>rows->back().first) || !std::isfinite(xx-rows->back().first)))
                    fail("table axis must increase");
                rows->emplace_back(xx,yy);
            }
            want(')');
            if (rows->size()<2) fail("table requires two rows");
            return {uy.dim,[fn=std::move(x.fn),rows,hold](double t) {
                const double arg=fn(t);
                if (arg<rows->front().first || arg>rows->back().first) {
                    if (!hold) throw std::domain_error("outside table range");
                    return arg<rows->front().first?rows->front().second:rows->back().second;
                }
                auto b=std::lower_bound(rows->begin(),rows->end(),arg,[](const Row& r,double v){return r.first<v;});
                if (b->first==arg) return b->second;
                auto a=b-1;
                const double f=(arg-a->first)/(b->first-a->first);
                return finite((1-f)*a->second+f*b->second);
            }};
        }
        Node primary() {
            if (take('(')) {
                auto a = sum();
                want(')');
                return a;
            }
            if (pos == src.size()) fail("expected operand");
            if (std::isdigit((unsigned char)src[pos]) || src[pos]=='.') {
                const double base=number();
                std::string unit;
                if (take('[')) {
                    unit=unitName();
                } else {
                    size_t begin = pos;
                    while (pos<src.size() && (std::isalpha((unsigned char)src[pos]) || (unsigned char)src[pos]>=128)) ++pos;
                    if(pos==begin && pos<src.size() && src[pos]=='%') ++pos;
                    unit = src.substr(begin,pos-begin);
                }
                const auto spec = Unit::parse(unit);
                const double n = finite(base*spec.scale);
                return {spec.dim,[n](double){return n;},unit.empty() && n==0};
            }
            const auto begin = pos;
            while (pos < src.size() && (std::isalnum((unsigned char)src[pos]) || src[pos]=='_')) ++pos;
            if (begin==pos) fail("expected variable");
            auto name = src.substr(begin,pos-begin);
            if (take('(')) {
                std::transform(name.begin(),name.end(),name.begin(),[](unsigned char c){return (char)std::tolower(c);});
                if (name=="prev") return lag();
                if (name=="table_hold" || name=="table_strict") return table(name=="table_hold");
                std::vector<Node> args;
                do { args.push_back(sum()); } while (take(','));
                want(')');
                return function(name,std::move(args));
            }
            if (name=="t" || name=="time") return {{0,0,1},[](double t){return t;}};
            if (name=="pi" || name=="PI") return {{},[](double){return 3.14159265358979323846;}};
            if (!resolve) fail("unknown variable " + name);
            return variable(name,resolve(name));
        }
        Node function(const std::string& name, std::vector<Node> args) {
            const size_t n = args.size();
            auto& a = args[0];
            if (n==1 && name=="abs")
                return {a.dim,[u=std::move(a.fn)](double t){return std::abs(u(t));}};
            if (n==1 && name=="sqrt") {
                auto d = a.dim;
                if (d.length%2 || d.mass%2 || d.time%2 || d.angle%2 || d.current%2) fail("sqrt requires even dimensions");
                return {{d.length/2,d.mass/2,d.time/2,d.angle/2,d.current/2},[u=std::move(a.fn)](double t){
                    return finite(std::sqrt(u(t)));
                }};
            }
            if (n==1 && (name=="sin" || name=="cos" || name=="tan" || name=="exp" || name=="log")) {
                const bool trig = name=="sin" || name=="cos" || name=="tan";
                if (!(a.dim == Dimension{}) && !(trig && a.dim == Dimension{0,0,0,1}))
                    fail("dimension mismatch in " + name);
                return {{},[u=std::move(a.fn),name](double t) {
                    double x=u(t);
                    if (name=="sin") return std::sin(x);
                    if (name=="cos") return std::cos(x);
                    if (name=="tan") return finite(std::tan(x));
                    return finite(name=="exp"?std::exp(x):std::log(x));
                }};
            }
            if (n==1 && (name=="asin" || name=="acos" || name=="atan")) {
                if (!(a.dim==Dimension{})) fail("dimension mismatch in " + name);
                return {{0,0,0,1},[u=std::move(a.fn),name](double t) {
                    double x=u(t);
                    return finite(name=="asin"?std::asin(x):name=="acos"?std::acos(x):std::atan(x));
                }};
            }
            if (n==2 && name=="atan2") {
                same(a,args[1]);
                return {{0,0,0,1},[y=std::move(a.fn),x=std::move(args[1].fn)](double t){
                    double xx=x(t),yy=y(t);
                    if (xx==0 && yy==0) throw std::domain_error("atan2 origin");
                    return std::atan2(yy,xx);
                }};
            }
            if (n==2 && (name=="min" || name=="max")) {
                auto d = same(a,args[1]);
                return {d,[u=std::move(a.fn),v=std::move(args[1].fn),name](double t) {
                    double x=u(t),y=v(t);
                    return name=="min" ? std::min(x,y) : std::max(x,y);
                }};
            }
            if (n==3 && name=="if_pos") {
                auto d = same(args[1],args[2]);
                return {d,[v=std::move(args)](double t){return v[0].fn(t)>0 ? v[1].fn(t) : v[2].fn(t);}};
            }
            if (n==3 && name=="clamp") {
                auto d = same(a,args[1]);
                same(a,args[2]); same(args[1],args[2]);
                if (a.zero && args[1].zero) d=args[2].dim;
                return {d,[v=std::move(args)](double t) {
                    const double low=v[1].fn(t),high=v[2].fn(t);
                    if (low>high) throw std::domain_error("invalid clamp interval");
                    return std::max(low,std::min(high,v[0].fn(t)));
                }};
            }
            if (n==5 && (name=="step" || name=="lerp")) {
                same(a,args[1]); same(a,args[3]); same(args[1],args[3]);
                auto d = same(args[2],args[4]);
                return {d,[v=std::move(args),name](double t) {
                    const double x=v[0].fn(t),start=v[1].fn(t),end=v[3].fn(t);
                    if (!(end>start)) throw std::domain_error("invalid step interval");
                    if (x<=start) return v[2].fn(t);
                    if (x>=end) return v[4].fn(t);
                    double f = (x-start)/(end-start);
                    if (name=="step") f=f*f*(3-2*f);
                    return finite(v[2].fn(t)*(1-f)+v[4].fn(t)*f);
                }};
            }
            fail("unknown function or argument count " + name);
        }
    };
};
} // namespace measure
} // namespace motion
