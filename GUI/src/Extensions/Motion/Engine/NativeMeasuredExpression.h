#pragma once
#include <QString>
#include <QHash>
#include <array>
#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <vector>

namespace MotionOcc {

// 标记载荷只接受数值、已绑定的测量、时间和下列纯函数。安装时构造有界的算术树，
// 试算时不查找模型、不读取全局状态。条件分支只计算被选中的子树。
class NativeMeasuredExpression {
public:
    static constexpr int limit=16;
    using Values=std::array<double,limit>;
    static QString symbol(int index)
    {
        return index>=0 && index<limit?QString(1,QLatin1Char("xvabcdefghijklmn"[index])):QString();
    }
    static bool valid(const QString& source,int inputs)
    {
        try {NativeMeasuredExpression test(source,inputs);return true;}
        catch (const std::exception&) {return false;}
    }
    NativeMeasuredExpression(const QString& expression,int inputs):inputCount(inputs)
    {
        if (inputs<0 || inputs>limit || expression.size()>8192) fail();
        const auto text=expression.toLower();
        Parser parser{*this,text};
        root=parser.formula(0,0);
        parser.skip();
        if (parser.at!=text.size()) fail();
        reduce(root);
    }
    double evaluate(double t,const Values& measurements) const
    {
        if (!std::isfinite(t)) fail();
        return compute(root,t,measurements);
    }
private:
    enum class Op : unsigned char {
        Number,Time,Input,Negative,Add,Subtract,Multiply,Divide,Power,
        Sin,Cos,Tan,Asin,Acos,Atan,Atan2,Sqrt,Abs,Min,Max,Exp,Log,Log10,
        Step,Step5,Branch,Impact,Bistop,Sign,Mod
    };
    struct Function {Op op;int arity;};
    struct Node {
        Op op=Op::Number;
        double value=0.;
        std::array<int,8> args{};
        int depth=1,arity=0;
    };
    std::vector<Node> nodes;
    int inputCount=0,root=-1;
    [[noreturn]] static void fail() {throw std::invalid_argument("载荷表达式、参数个数或测量引用无效。");}
    static double finite(double value)
    {
        if (!std::isfinite(value)) throw std::domain_error("载荷表达式在当前状态无定义，请核对分母、幂和函数范围。");
        return value;
    }
    static double stop(double p,double rate,double k,double exponent,double damping,double width)
    {
        if (k<0. || !(exponent>0.) || damping<0. || !(width>0.))
            throw std::domain_error("限位刚度和阻尼应为非负数，力指数和阻尼渐入深度必须为正。");
        if (!(p>0.)) return 0.;
        const double fraction=std::min(1.,p/width);
        return std::max(0.,finite(k*std::pow(p,exponent)-damping*rate*fraction*fraction*(3.-2.*fraction)));
    }
    double compute(int index,double t,const Values& input) const
    {
        const auto& n=nodes[size_t(index)];
        const auto arg=[&](int i){return compute(n.args[size_t(i)],t,input);};
        switch (n.op) {
        case Op::Number:return n.value;
        case Op::Time:return t;
        case Op::Input:return finite(input[size_t(n.args[0])]);
        case Op::Negative:return -arg(0);
        case Op::Add:return finite(arg(0)+arg(1));
        case Op::Subtract:return finite(arg(0)-arg(1));
        case Op::Multiply:return finite(arg(0)*arg(1));
        case Op::Divide:return finite(arg(0)/arg(1));
        case Op::Power:return finite(std::pow(arg(0),arg(1)));
        case Op::Sin:return std::sin(arg(0));
        case Op::Cos:return std::cos(arg(0));
        case Op::Tan:return finite(std::tan(arg(0)));
        case Op::Asin:return finite(std::asin(arg(0)));
        case Op::Acos:return finite(std::acos(arg(0)));
        case Op::Atan:return std::atan(arg(0));
        case Op::Atan2:return std::atan2(arg(0),arg(1));
        case Op::Sqrt:return finite(std::sqrt(arg(0)));
        case Op::Abs:return std::abs(arg(0));
        case Op::Min:return std::min(arg(0),arg(1));
        case Op::Max:return std::max(arg(0),arg(1));
        case Op::Exp:return finite(std::exp(arg(0)));
        case Op::Log:return finite(std::log(arg(0)));
        case Op::Log10:return finite(std::log10(arg(0)));
        case Op::Sign:return std::copysign(std::abs(arg(0)),arg(1));
        case Op::Mod:return finite(std::fmod(arg(0),arg(1)));
        case Op::Branch: {
            const auto choice=arg(0);
            return arg(choice<0.?1:choice==0.?2:3);
        }
        case Op::Step:case Op::Step5: {
            const auto x=arg(0),a=arg(1),b=arg(3);
            if (!(b>a)) throw std::domain_error("阶跃的结束位置必须大于起始位置。");
            if (x<=a) return arg(2);
            if (x>=b) return arg(4);
            const double u=(x-a)/(b-a);
            const double f=n.op==Op::Step?u*u*(3-2*u):u*u*u*(10+u*(6*u-15));
            return finite((1-f)*arg(2)+f*arg(4));
        }
        case Op::Impact:return stop(finite(arg(2)-arg(0)),arg(1),arg(3),arg(4),arg(5),arg(6));
        case Op::Bistop: {
            const double x=arg(0),v=arg(1),lo=arg(2),hi=arg(3);
            if (!(hi>lo)) throw std::domain_error("双侧限位的上限必须大于下限。");
            const double side=x>hi?-1.:1.;
            return side*stop(finite(x>hi?x-hi:lo-x),side*v,arg(4),arg(5),arg(6),arg(7));
        }
        }
        fail();
    }
    // 只化简一定会求值的子树。条件未知时，分支内的定义域留到实际选中后核对。
    bool reduce(int index)
    {
        auto& n=nodes[size_t(index)];
        if (n.op==Op::Number) return true;
        if (n.op==Op::Time || n.op==Op::Input) return false;
        const auto child=[&](int k){return n.args[size_t(k)];};
        const auto known=[&](int k){return nodes[size_t(child(k))].op==Op::Number;};
        const auto number=[&](int k){return nodes[size_t(child(k))].value;};
        const auto choose=[&](int k){
            const int selected=child(k);
            const bool constant=reduce(selected);
            n=nodes[size_t(selected)];
            return constant;
        };
        if (n.op==Op::Branch) {
            if (!reduce(child(0))) return false;
            return choose(number(0)<0.?1:number(0)==0.?2:3);
        }
        if (n.op==Op::Step || n.op==Op::Step5) {
            const bool x=reduce(child(0)),start=reduce(child(1)),end=reduce(child(3));
            if (start && end && number(3)<=number(1)) fail();
            if (!x || !start || !end) return false;
            if (number(0)<=number(1)) return choose(2);
            if (number(0)>=number(3)) return choose(4);
        }
        bool constant=true;
        for (int k=0;k<n.arity;++k) if (!reduce(child(k))) constant=false;
        if ((n.op==Op::Divide || n.op==Op::Mod) && known(1) && number(1)==0.) fail();
        if (n.op==Op::Impact || n.op==Op::Bistop) {
            const int k=n.op==Op::Impact?3:4;
            if ((known(k) && number(k)<0.) || (known(k+1) && number(k+1)<=0.) ||
                (known(k+2) && number(k+2)<0.) || (known(k+3) && number(k+3)<=0.) ||
                (k==4 && known(2) && known(3) && number(3)<=number(2))) fail();
        }
        if (constant) n={Op::Number,compute(index,0.,Values{})};
        return constant;
    }
    struct Parser {
        NativeMeasuredExpression& owner;
        const QString& s;
        int at=0;
        void skip() {while (at<s.size() && s.at(at).isSpace()) ++at;}
        bool take(char c) {
            skip();
            if (at>=s.size() || s.at(at)!=c) return false;
            ++at;return true;
        }
        int append(Node n,int arity=0) {
            for (int j=0;j<arity;++j)
                n.depth=std::max(n.depth,owner.nodes[size_t(n.args[size_t(j)])].depth+1);
            if (n.depth>96 || owner.nodes.size()>=1536) fail();
            n.arity=arity;
            owner.nodes.push_back(n);
            return int(owner.nodes.size()-1);
        }
        int formula(int minimum,int depth) {
            if (depth>80) fail();
            int left=-1;
            if (take('+')) left=formula(3,depth+1);
            else if (take('-')) {
                Node n{Op::Negative};n.args[0]=formula(3,depth+1);
                left=append(n,1);
            } else if (take('(')) {
                left=formula(0,depth+1);
                if (!take(')')) fail();
            } else left=primary(depth+1);
            while (true) {
                skip();
                if (at>=s.size()) break;
                const auto op=s.at(at).toLatin1();
                const int rank=op=='+' || op=='-'?1:op=='*' || op=='/'?2:op=='^'?4:-1;
                if (rank<minimum) break;
                ++at;
                Node n{op=='+'?Op::Add:op=='-'?Op::Subtract:op=='*'?Op::Multiply:op=='/'?Op::Divide:Op::Power};
                n.args[0]=left;n.args[1]=formula(rank+(op=='^'?0:1),depth+1);
                left=append(n,2);
            }
            return left;
        }
        int primary(int depth) {
            skip();
            if (at>=s.size() || depth>80) fail();
            const int start=at;
            if (s.at(at).isDigit() || s.at(at)=='.') {
                while (at<s.size() && s.at(at).isDigit()) ++at;
                if (at<s.size() && s.at(at)=='.') {
                    ++at;
                    while (at<s.size() && s.at(at).isDigit()) ++at;
                }
                if (at<s.size() && s.at(at)=='e') {
                    ++at;
                    if (at<s.size() && (s.at(at)=='+' || s.at(at)=='-')) ++at;
                    while (at<s.size() && s.at(at).isDigit()) ++at;
                }
                bool ok=false;
                const auto value=s.mid(start,at-start).toDouble(&ok);
                if (!ok || !std::isfinite(value)) fail();
                return append({Op::Number,value});
            }
            while (at<s.size() && s.at(at).isLetterOrNumber()) ++at;
            const auto word=s.mid(start,at-start);
            if (word.isEmpty()) fail();
            if (word=="pi") return append({Op::Number,3.14159265358979323846});
            if (word=="time" || word=="t") return append({Op::Time});
            for (int i=0;i<owner.inputCount;++i) if (word==symbol(i)) {
                Node n{Op::Input};n.args[0]=i;return append(n);
            }
            static const QHash<QString,Function> functions{
                {"sin",{Op::Sin,1}},{"cos",{Op::Cos,1}},{"tan",{Op::Tan,1}},{"asin",{Op::Asin,1}},
                {"acos",{Op::Acos,1}},{"atan",{Op::Atan,1}},{"atan2",{Op::Atan2,2}},{"sqrt",{Op::Sqrt,1}},
                {"abs",{Op::Abs,1}},{"exp",{Op::Exp,1}},{"log",{Op::Log,1}},{"log10",{Op::Log10,1}},
                {"pow",{Op::Power,2}},{"min",{Op::Min,2}},{"max",{Op::Max,2}},{"sign",{Op::Sign,2}},
                {"step",{Op::Step,5}},{"step5",{Op::Step5,5}},{"if",{Op::Branch,4}},{"mod",{Op::Mod,2}},
                {"impact",{Op::Impact,7}},{"bistop",{Op::Bistop,8}}};
            const auto fn=functions.constFind(word);
            if (fn==functions.cend() || !take('(')) fail();
            Node n{fn->op};
            for (int i=0;i<fn->arity;++i) {
                if (i>0 && !(i==1 && fn->op==Op::Branch && take(':')) && !take(',')) fail();
                n.args[size_t(i)]=formula(0,depth+1);
            }
            if (!take(')')) fail();
            return append(n,fn->arity);
        }
    };
};
} // namespace MotionOcc
