#ifndef MOTION_COSIMULATION_H
#define MOTION_COSIMULATION_H

#include "motion/cosimulation/ApiCosimulation.h"

#include "motion/utils/Socket.h"

#include "motion/core/Matrix.h"

namespace motion {
namespace cosimul {

/// @addtogroup 协同仿真_module
/// @{

/// Class for 协同仿真 interface.
/// Typically, a C::E program can instance an object
/// from this class and use it to communicate with a 3rd party
/// simulation tool at each time step. The communication is based
/// on TCP sockets, where vectors of scalar values are exchanged
/// back and forth.
/// In this case, C::E will work as a server, waiting for
/// a client to talk with.

class MotionApiCosimulation MotionCosimulation {
  public:
    /// Create a co-simulation interface.
    MotionCosimulation(utils::MotionSocketFramework& mframework,  ///< socket framework
                   int n_in_values,                       ///< number of scalar variables to receive each timestep
                   int n_out_values                       ///< number of scalar variables to send each timestep
    );

    ~MotionCosimulation();

    /// Wait for a client to connect to the interface,
    /// on a given port, and wait until not connected.
    /// \a aport is a free port number, for example 50009.
    bool WaitConnection(int aport);

    /// Exchange data with the client, by sending a
    /// vector of floating point values over TCP socket
    /// connection (values are double precision, little endian, 4 bytes each)
    /// Simulator actual time is also passed as first value.
    bool SendData(double mtime, MotionVectorConstRef mdata);

    /// Exchange data with the client, by receiving a
    /// vector of floating point values over TCP socket
    /// connection (values are double precision, little endian, 4 bytes each)
    /// External time is also received as first value.
    bool ReceiveData(double& mtime, MotionVectorRef mdata);

  private:
    motion::utils::MotionSocketTCP* myServer;
    motion::utils::MotionSocketTCP* myClient;
    int nport;

    int in_n;
    int out_n;
};

/// @} 协同仿真_module

}  // end namespace cosimul
}  // end namespace motion

#endif
