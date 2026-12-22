#include "check_models.h"
#include "cable/spring_regression.h"
#include "cable/pulley_regression.h"
#include "cable/multi_pulley_regression.h"
#include "cable/spatial_pulley.h"
#include "cable/skew_lift_regression.h"
#include "cable/winch_regression.h"
#include "cable/flexible_regression.h"
#include "cable/cable_energy.h"
#include "cable/cable_damp.h"
#include "cable/cable_route.h"
#include "cable/cable_sections.h"
#include "cable/cable_contact.h"
#include "cable/rope_area.h"
#include "cable/cable_tangent.h"
#include "cable/cable_review.h"
#include "cable/cable_section_use.h"
#include "cable/cable_lengths.h"
#include "cable/cable_stations.h"
#include "cable/cable_spans.h"
#include "cable/cable_routing.h"

int main(int argc, char** argv)
{
    QCoreApplication app(argc,argv);
    if (argc < 2) return 2;
    library = QDir(app.arguments().at(1));
    auto run = [](const char* label, auto check) {
        err.clear();
        try { check(); }
        catch (const std::exception& e) { test(label,false,QString::fromUtf8(e.what()) + err); }
    };
    run("阻尼基准",checkSpringRegression);
    run("单滑轮",checkPulleyRegression);
    run("多滑轮",checkMultiPulleyRegression);
    run("空间绕绳",checkSpatialPulleys);
    run("空间脱离",checkSkewLiftRegression);
    run("卷筒收放",checkWinch);
    run("柔性线缆",checkFlexibleRegression);
    run("预弯索能量",checkCableEnergy);
    run("结构阻尼",checkCableDamping);
    run("路径与弯曲检查表",checkCableRoute);
    run("截面和夹具",checkCableSections);
    run("节点接触",checkCableContacts);
    run("承载面积",checkRopeArea);
    run("接触切线",checkCableContactTangents);
    run("线缆参数",checkCableUnits);
    run("线缆结果复核",cable_review_tests::run);
    run("检查外径与材料取用",cable_section_tests::run);
    run("柔性线缆原长",cable_length_tests::run);
    run("中夹材料位置",cable_station_tests::run);
    run("夹具间余量",cable_span_tests::run);
    run("线缆路径优化",cable_routing_tests::run);
    return failures ? 1 : 0;
}
