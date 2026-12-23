#include "MotionMapping_p.h"
#include "Engine/NativeMeasuredExpression.h"
#include <QLocale>
#include <motion/functions/Function_Expr.h>
#include <cmath>
#include <stdexcept>

namespace MxMotionExt::Migration {
namespace {
constexpr double radPerDeg=0.017453292519943295769;
QString literal(double x) {return QString::number(x,'g',QLocale::FloatingPointShortest);}

// 将五次阶跃写成有界的归一化多项式。零宽、倒序以及随状态移动的断点均须单独确认。
bool expandSmoothSteps(QString& text)
{
    static const QRegularExpression function(R"(\bstep5\s*\()",QRegularExpression::CaseInsensitiveOption);
    for (int calls=0;;++calls) {
        const auto found=function.match(text);
        if (!found.hasMatch()) return true;
        if (calls>=12) return false;
        int right=found.capturedEnd(),depth=1;
        while (right<text.size() && depth>0) {
            const auto c=text[right++];
            if (c=='(') ++depth;
            if (c==')') --depth;
        }
        if (depth!=0) return false;
        const auto args=splitList(text.mid(found.capturedEnd(),right-found.capturedEnd()-1));
        if (args.size()!=5) return false;
        double a=0,b=0;
        if (!number(args[1],a) || !number(args[3],b) || b<=a || !std::isfinite(b-a)) return false;
        const auto u=QStringLiteral("min(1,max(0,((%1)-(%2))/(%3)))").arg(args[0],literal(a),literal(b-a));
        const auto expr=QStringLiteral("((%1)+((%2)-(%1))*(%3)^3*(10+(%3)*(6*(%3)-15)))").arg(args[2],args[4],u);
        if (expr.size()>4096) return false;
        text.replace(found.capturedStart(),right-found.capturedStart(),expr);
        if (text.size()>4096) return false;
    }
}

}

// 仅编译求解器支持的纯数值子集。逐词识别，避免替换名称或把引用误当时间。
bool compileFormula(const QString& source,double timeScale,double outputScale,QString& output,
                    double* constant,bool allowState,int measuredInputs)
{
    auto s=unquote(source);
    const bool measured=measuredInputs>=0;
    if (s.size()>4096 || (!measured && !expandSmoothSteps(s))) return false;
    if (s.isEmpty() || s.size()>4096 || !std::isfinite(outputScale) || timeScale<=0.) return false;
    static const QRegularExpression token(
        R"((?:\d+\.?\d*|\.\d+)(?:[eE][+-]?\d+)?[dDrR]?|[A-Za-z_][A-Za-z_0-9]*|\*\*|[(),:+*/^\-])");
    static const QSet<QString> functions={"sin","cos","tan","asin","acos","atan","atan2","sqrt",
        "exp","log","log10","abs","min","max","step","pow","pi"};
    static const QSet<QString> measuredFunctions={"step5","impact","bistop","if","sign","mod"};
    QString text;
    int depth=0,count=0;
    for (int i=0;i<s.size();) {
        if (s[i].isSpace()) {++i;continue;}
        const auto found=token.match(s,i,QRegularExpression::NormalMatch,QRegularExpression::AnchoredMatchOption);
        if (!found.hasMatch() || ++count>1024) return false;
        i=found.capturedEnd();
        auto word=found.captured(0).toLower();
        if (word[0].isDigit() || word[0]=='.') {
            double val=0;
            if (!number(word,val,1)) return false;
            word=literal(val);
        } else if (word=="**") word="^";
        else if (word=="dtor") word=literal(radPerDeg);
        else if (word=="rtod") word=literal(1/radPerDeg);
        else if (word=="time" || word=="t") {
            if (constant) return false;
            word=timeScale==1.?QStringLiteral("t"):QStringLiteral("(t/%1)").arg(literal(timeScale));
        } else if (word=="x" || word=="v" || (measured && word.size()==1 && word.front()>='a' && word.front()<='n')) {
            if (constant || !allowState) return false;
        } else if (word[0].isLetter() || word[0]=='_') {
            if (word=="ln") word="log";
            if (!functions.contains(word) && !(measured && measuredFunctions.contains(word))) return false;
        } else if (word=="(" && ++depth>64) return false;
        else if (word==")" && --depth<0) return false;
        if (!text.isEmpty() && (text.back().isLetterOrNumber() || text.back()=='.') &&
            (word.front().isLetterOrNumber() || word.front()=='.')) return false;
        text+=word;
    }
    if (depth!=0) return false;
    if (outputScale!=1.) text="("+text+")*("+literal(outputScale)+")";
    if (measured) {
        if (!MotionOcc::NativeMeasuredExpression::valid(text,measuredInputs)) return false;
        output=text;
        return true;
    }
    try {
        motion::MotionFunction_Expr expression(text.toStdString());
        if (!expression.IsValid()) return false;
        const double atStart=expression.Get_y(0);
        if (!std::isfinite(atStart)) return false;
        if (constant) *constant=atStart;
    } catch (const std::domain_error&) {
        // 定义域错误必须作为此属性的预检错误，不能越过界面线程边界。
        return false;
    } catch (const std::invalid_argument&) {
        return false;
    }
    output=text;
    return true;
}
namespace {
// 对已通过语法检查并统一单位的时间多项式作两次解析积分。禁止对任意函数采点拟合，
// 否则短促驱动可能在采样点之间丢失，后续动作也会使用错误的末状态。
class DrivePolynomial {
    using Series=QVector<double>;
    static constexpr int degreeLimit=12;
    QString source;
    int pos=0;
    bool good=true;
    bool take(QChar ch) {
        if (pos>=source.size() || source[pos]!=ch) return false;
        ++pos;return true;
    }
    Series reject() {good=false;return {0.};}
    Series multiply(const Series& a,const Series& b) {
        const int count=a.size()+b.size()-1;
        if (count>degreeLimit+1) return reject();
        Series product(count,0.);
        for (int i=0;i<a.size();++i)
            for (int j=0;j<b.size();++j) product[i+j]+=a[i]*b[j];
        return product;
    }
    Series expression(int level) {
        if (!good || level>48) return reject();
        auto value=term(level+1);
        while (good && pos<source.size() && (source[pos]=='+' || source[pos]=='-')) {
            const double sign=source[pos++]=='+'?1.:-1.;
            const auto next=term(level+1);
            if (next.size()>value.size()) value.resize(next.size());
            for (int i=0;i<next.size();++i) value[i]+=sign*next[i];
        }
        return value;
    }
    Series term(int level) {
        auto value=factor(level+1);
        while (good && pos<source.size() && (source[pos]=='*' || source[pos]=='/')) {
            const bool divide=source[pos++]=='/';
            const auto next=factor(level+1);
            if (divide) {
                if (next.size()!=1 || next[0]==0.) return reject();
                for (auto& v:value) v/=next[0];
            } else value=multiply(value,next);
        }
        return value;
    }
    Series factor(int level) {
        if (!good || level>48) return reject();
        double sign=1.;
        while (pos<source.size() && (source[pos]=='+' || source[pos]=='-'))
            if (source[pos++]=='-') sign=-sign;
        Series value;
        if (take('(')) {
            value=expression(level+1);
            if (!take(')')) return reject();
        } else if (take('t')) value={0.,1.};
        else if (source.mid(pos,2)=="pi") {value={std::acos(-1.)};pos+=2;}
        else {
            static const QRegularExpression decimal(R"((?:\d+\.?\d*|\.\d+)(?:[eE][+-]?\d+)?)");
            const auto numeric=decimal.match(source,pos,QRegularExpression::NormalMatch,QRegularExpression::AnchoredMatchOption);
            double v=0.;
            if (!numeric.hasMatch() || !number(numeric.captured(0),v)) return reject();
            pos=numeric.capturedEnd();value={v};
        }
        if (take('^')) {
            const auto exponent=factor(level+1);
            if (exponent.size()!=1 || !std::isfinite(exponent[0]) || exponent[0]<0. ||
                exponent[0]>degreeLimit || std::floor(exponent[0])!=exponent[0]) return reject();
            const auto base=value;
            value={1.};
            for (int i=0;i<int(exponent[0]) && good;++i) value=multiply(value,base);
        }
        for (auto& v:value) v*=sign;
        return value;
    }
public:
    bool integrate(const QString& input,double rate,QString& position) {
        source=input;
        const auto coefficients=expression(0);
        if (!good || pos!=source.size() || !std::isfinite(rate)) return false;
        QString tail;
        for (int n=coefficients.size()-1;n>=0;--n) {
            const double value=coefficients[n]/((n+1.)*(n+2.));
            if (!std::isfinite(value)) return false;
            if (value==0. && tail.isEmpty()) continue;
            tail=tail.isEmpty()?literal(value):"("+literal(value)+")+t*("+tail+")";
        }
        position=tail.isEmpty()?literal(rate)+"*t":"t*(("+literal(rate)+")+t*("+tail+"))";
        return true;
    }
};
} // namespace

bool accelerationPosition(const QString& source,double timeScale,double displacementScale,double rate,QString& position)
{
    QString normalized;
    if (!compileFormula(source,timeScale,displacementScale/(timeScale*timeScale),normalized)) return false;
    return DrivePolynomial{}.integrate(normalized,rate,position);
}

} // namespace MxMotionExt::Migration
