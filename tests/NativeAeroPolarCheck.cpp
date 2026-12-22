// 独立回归。链接本端原生求解对象与 Qt，参数为练习 20 的 section-polar.csv。
#include "NativeAeroPolar.h"
#include <QTemporaryFile>
#include <cstdio>

int main(int argc,char** argv) {
    if(argc!=2)return 2;
    QString error;
    QJsonArray data;
    auto read=[&](const QString& path) {
        return MotionOcc::readAeroPolar(path,data,error);
    };
    int failed=0,total=0;
    auto check=[&](bool ok,const char* label) {
        ++total;
        if(!ok) { ++failed;std::fprintf(stderr,"FAIL %s %s\n",label,error.toUtf8().constData()); }
    };
    const QJsonArray zero{0.,.45,.03};
    check(read(QString::fromLocal8Bit(argv[1])) && data.size()==9 && data[3].toArray()==zero,"exercise 20");
    auto parse=[&](const QByteArray& bytes) {
        QTemporaryFile file;
        if(!file.open() || file.write(bytes)!=bytes.size() || !file.flush())return false;
        file.close();
        return read(file.fileName());
    };
    auto valid=[&](const QByteArray& bytes,const char* label) {
        const bool ok=parse(bytes);
        const auto last=data.isEmpty()?QJsonArray{}:data.last().toArray();
        check(ok && error.isEmpty() && data.size()==2 && data[0].toArray()==zero &&
              last.size()==3 && std::abs(last[0].toDouble()-30.)<1.e-10 &&
              last[1].toDouble()==-.4 && last[2].toDouble()==.1,label);
    };
    valid("\xef\xbb\xbf\n攻角[deg],CD,CL\r\n0,.03,.45\r\n30,.1,-.4\r\n","swapped positive coefficients");
    valid("Cd[1]\talpha[rad]\tCl\n.03\t0\t.45\n.1\t0.5235987755982988\t-.4","rad angle middle");
    valid("升力系数;阻力系数;迎角(°)\n.45;.03;0\n-.4;.1;30","Chinese angle last");
    valid("alpha,CL,CD\n0,.45,.03\n30,-.4,.1","legacy header");
    valid("0,.45,.03\n30,-.4,.1","no header");
    valid("0[deg],.45,.03\n0.5235987755982988[rad],-.4,.1","inline units");
    const auto before=data;
    for(const auto* bytes:{
        "攻角[deg],CL,CL\n0,.45,.03\n30,-.4,.1",
        "Alpha[deg],Cl,升力系数\n0,.45,.03\n30,-.4,.1",
        "alpha,CL,Cm\n0,.45,.03\n30,-.4,.1",
        "alpha[s],CL,CD\n0,.45,.03\n30,-.4,.1",
        "alpha,CL[N],CD\n0,.45,.03\n30,-.4,.1",
        "alpha[rad],CL,CD\n0,.45,.03\n2,-.4,.1",
        "CD,CL,攻角[°]\n.03,.45,0\n-.1,.4,30",
        "alpha,CL,CD\n0,.45,.03\n0,-.4,.1",
        "0,.45,.03\n30,-.4,.1\n10,.2,.2",
        "0,.45,.03\n10[s],.1,.2",
        "0,.45,.03\n30,,.1",
        "0,.45,.03\n30,NaN,.1",
        "0,.45,.03\n10,.1,.2,.3",
        "0,.45,.03\n"
    })check(!parse(bytes) && !error.isEmpty() && data==before,bytes);
    std::printf("Aero polar: %d/%d passed\n",total-failed,total);
    return failed?1:0;
}
