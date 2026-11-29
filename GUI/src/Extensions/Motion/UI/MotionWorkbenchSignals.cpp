#include "MotionWorkbenchSignals.h"

namespace MxMotionExt
{
    MotionWorkbenchSignals* MotionWorkbenchSignals::instance()
    {
        static MotionWorkbenchSignals s_instance;
        return &s_instance;
    }
}
