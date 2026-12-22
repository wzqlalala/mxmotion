#pragma once
#include <QVector3D>
#include <QString>

namespace MxPluginSdk {
// 可选的编辑期视口接口。回调只在本次对话框内使用，零件、坐标及图元均由宿主管理。
struct VehicleScene {
    int version = 1;
    void* context = nullptr;
    void (*preview)(void*,int columns,const QVector3D* grid,int count,
                    const QVector3D* frame,bool road,int body) = nullptr;
    bool (*pick)(void*,int dimension,bool axis,QVector3D& result,QString& error) = nullptr;
};
}
