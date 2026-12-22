// 独立回归入口。与两端各自的 NativeKinematicStudy.cpp 和 QtCore 链接。
// 可选参数为点轨迹面板直接导出的世界坐标系 CSV 文件。
#include "NativeKinematicStudy.h"
#include <QCoreApplication>
#include <QFile>
#include <cstdio>

int main(int argc,char** argv) {
    QCoreApplication app(argc,argv);
    using namespace MotionOcc;
    std::vector<PathSample> samples;
    QString error;
    int failed=0,checks=0;
    bool worldOnly=false;
    auto test=[&](bool ok,const char* name) {
        ++checks;
        if(!ok) {
            ++failed;
            std::fprintf(stderr,"%s: %s\n",name,qPrintable(error));
        }
    };
    auto read=[&](const QByteArray& bytes){return parseStudyTargets(bytes,samples,error,&worldOnly);};
    auto reject=[&](const QByteArray& bytes,const char* reason) {
        worldOnly=true;samples.resize(1);
        test(!read(bytes) && error.contains(reason) && samples.empty() && !worldOnly,reason);
    };
    const QByteArray header="\xef\xbb\xbftime_s,x_mm,y_mm,z_mm,frame,source,reference,run_id,partial\r\n";
    const QByteArray head=header+"4,1,2,3,50,M1,World,\"run,1\"\"a\",0\r\n";
    const QByteArray middle="4.25,1,2,3,60,M1,World,\"run,1\"\"a\",0\r\n";
    const QByteArray last="5,7,8,9,61,M1,World,\"run,1\"\"a\",0\r\n";
    const auto data=head+middle+last;
    test(read(data) && worldOnly && samples.size()==3 && samples.front().seconds==0 &&
         samples[1].seconds==.25 && samples[1].positionMm==samples.front().positionMm &&
         samples.back().seconds==1 && samples.back().positionMm==Vector3d{7,8,9},"九列不等间隔及停留");
    test(read("x;y;z\n1;2;3\n4;5;6\n7;8;9") && !worldOnly && samples[1].seconds==.5,"三列等进度");
    test(read("progress\tx_mm\ty_mm\tz_mm\n0\t1\t2\t3\n.25\t4\t5\t6\n1\t7\t8\t9") &&
         !worldOnly && samples[1].seconds==.25 && samples[1].positionMm[0]==4,"四列含进度");
    test(parseStudyTargets("1,2,3\n4,5,6",samples,error) && samples.size()==2,"无表头");
    reject("time_s,x_mm,y_mm,z_mm\n0,1,2,3\n1,4,5,6","进度");
    reject("x_m,y_m,z_m\n1,2,3\n4,5,6","单位");
    reject("0,1,2,3\n0,4,5,6","严格递增");
    reject(head,"至少");
    reject(QByteArray(data).replace("time_s","time_ms"),"表头");
    reject(QByteArray(data).replace("z_mm","z_m"),"表头");
    reject(QByteArray(data).replace("World","B1"),"世界坐标系");
    reject(head+QByteArray(middle).replace("World","B1")+last,"世界坐标系");
    reject(head+QByteArray(middle).replace(",0\r",",1\r")+last,"完整求解");
    reject(head+QByteArray(middle).replace("M1","J1")+last,"测点来源");
    reject(head+QByteArray(middle).replace("run","other")+last,"运行编号");
    reject(head+QByteArray(middle).replace("\"run,1\"\"a\"","\"\"")+last,"运行编号");
    reject(head+QByteArray(middle).replace("4.25","4")+last,"时间");
    reject(head+QByteArray(middle).replace("4.25","3.5")+last,"时间");
    reject(head+QByteArray(middle).replace("60","49")+last,"帧号");
    reject(head+QByteArray(middle).replace("60","1.5")+last,"帧号");
    reject(head+QByteArray(middle).replace("4.25","nan")+last,"有效数值");
    reject(head+QByteArray(middle).replace("a\",0","a,0")+last,"引号");
    reject(head+"0.5,1,2,3\n"+last,"列数");
    reject(QByteArray(8*1024*1024+1,'0'),"8 MB");
    for(const auto& path:app.arguments().mid(1)) {
        QFile file(path);
        test(file.open(QIODevice::ReadOnly) && read(file.readAll()) && worldOnly &&
             samples.front().seconds==0. && samples.back().seconds==1.,qPrintable(path));
    }
    std::printf("study_targets: %d passed, %d failed\n",checks-failed,failed);
    return failed?1:0;
}
