#pragma once
#include "../check_models.h"

// 相同预张力、两个显示直径。只用明确给出的承载面积作名义拉应力。
inline void checkRopeArea() {
    auto point=[](double x,double y) {return QJsonObject{{"x",x},{"y",y},{"z",0.}};};
    for (double d : {.32, 11.}) for(double area : {0., 5., 10.}) {
        Doc doc;
        const auto i=point(-100.,-30.), j=point(-100.,30.), o=point(0.,0.);
        for(int k=1;k<=3;++k)
            put(doc,"bodies",{{"id",k},{"name",QString("轮架%1").arg(k)},
                {"isFixed",k==3},{"mass",1.},{"centerOfMass",k==1?i:(k==2?j:o)},
                {"inertia",QJsonArray{500.,500.,500.,0.,0.,0.}}});
        QJsonObject rope{{"id",1},{"name","牵引绳"},{"bodyIId",1},{"bodyJId",2},
            {"localI",i},{"localJ",j},{"preloadMode","PreloadForce"},{"preloadForce",40.},
            {"stiffness",10.},{"damping",0.},{"visualDiameter",d}};
        if(area>0.)rope["stressArea"]=area;
        auto line=rope;
        const bool useMarkers=d>1.;
        if (useMarkers) {
            for (int k:{1,2}) {
                put(doc,"markers",{{"id",k},{"name",QString("端点%1").arg(k)},
                    {"bodyId",k},{"localPosition",k==1?i:j},{"localRotation",QJsonObject{{"w",1.},{"x",0.},{"y",0.},{"z",0.}}}});
            }
            for (auto key:{"bodyIId","bodyJId","localI","localJ"}) line.remove(key);
            line["markerIId"]=1;line["markerJId"]=2;
        }
        put(doc,"tensionCables",line);
        rope["pulleys"]=QJsonArray{QJsonObject{{"bodyId",3},{"center",o},{"axis",QJsonObject{
            {"x",0.},{"y",0.},{"z",1.}}},{"radius",30.},{"wrapSide",1}}};
        rope["name"]="半圆绕绳";
        put(doc,"pulleyCables",rope);
        put(doc,"scenarios",{{"id",1},{"name","初张力"},{"analysisType","Dynamic"},
            {"gravity",o},{"stepSize",1.e-5},{"endTime",1.e-4}});
        const auto r=solve(doc);
        require(r.complete() && r.frames.size()>=2,"求解未完成");
        for (int k:{2,3}) {
            const QString group=k==2?"pulleyCables":"tensionCables";
            const QString title=k==2?"滑轮拉索":"只拉绳索";
            const auto name=title+QString(" 显示直径 %1 mm，承载面积 %2").arg(d)
                .arg(area>0.?QString("%1 mm²").arg(area):QString("未给定"));
            auto mesh=std::find_if(r.flexBodies.begin(),r.flexBodies.end(),[k](const auto& m){
                return m.bodyId==-10000*k-1;
            });
            require(mesh!=r.flexBodies.end() && mesh->nodePositions.size()==r.frames.size(),name+" 运动网格缺失");
            if (k==3) {
                double endpointError=0.;
                for (auto side:{0,1}) {
                    const auto& positions=channel(r,group,1,side?"PointJ":"PointI");
                    for (std::size_t frame=0;frame<r.frames.size();++frame) {
                        const auto& nodes=mesh->nodePositions[frame];
                        require(nodes.size()>=6,name+" 端面丢失");
                        for (int axis=0;axis<3;++axis)
                            endpointError=std::max(endpointError,std::abs(nodes[nodes.size()-6+3*side+axis]-positions.at(3*frame+axis)));
                    }
                }
                test(name+(useMarkers?" 两标记端点与时程一致":" 直接定义端点与时程一致"),
                    endpointError<1.e-8,QString("最大距离偏差 %1 mm").arg(endpointError));
            }
            const auto c=std::find_if(r.channels.begin(),r.channels.end(),[&](const auto& a){
                return a.sourceType==group && a.sourceId==1 && a.variable=="MaxNominalStress";
            });
            const auto& f=channel(r,group,1,k==2?"MaxTension":"Magnitude");
            if(area<=0.) {
                test(name,std::abs(f.at(0)-40.)<1.e-6 && c==r.channels.end() && mesh->modalCoordinates.empty(),
                     QString("初张力 %1 N，未推算应力").arg(f.at(0)));
                continue;
            }
            require(c!=r.channels.end() && c->values.size()==r.frames.size(),name+" 没有应力通道");
            require(mesh->modalCoordinates.size()==r.frames.size(),name+" 无应力场");
            double err=0.;
            for(std::size_t j=0;j<r.frames.size();++j) {
                const auto& field=mesh->modalCoordinates[j];
                require(3*field.size()==mesh->nodePositions[j].size(),name+" 点数不符");
                err=std::max(err,std::abs(c->values[j]-f.at(j)/area));
                for(double value:field) err=std::max(err,std::abs(value-f.at(j)/area));
            }
            test(name,std::abs(f.at(0)-40.)<1.e-6 && err<1.e-6,
                QString("初张力 %1 N，名义应力 %2 MPa，最大偏差 %3 MPa").arg(f.at(0)).arg(c->values[0]).arg(err));
        }
    }
}
