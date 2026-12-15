#ifndef MOTION_SOCKET_H
#define MOTION_SOCKET_H

// This version is for both Windows and UNIX, the following statements
// are used to set the flags WINDOWS_XP or UNIX that in these few files of 'socket'
// code are used for conditional compilation
#if (defined _WIN32)
    #define WINDOWS_XP
#endif
#if (defined(__linux__) || defined(__APPLE__))
    #define UNIX
#endif

// Based on the work of Liyang Yu in the tutorial of Codeproject

#include "motion/core/ApiCE.h"
#include "motion/core/Log.h"

#ifdef UNIX
    #include <sys/socket.h>
    #include <unistd.h>
    #include <fcntl.h>
    #include <cerrno>
    #include <arpa/inet.h>
    #include <netdb.h>
    #include <netinet/in.h>
    #include <iostream>
    #include <sys/types.h>
    //#include <stropts.h>
    #include <sys/ioctl.h>
    #include <cstdio>
    #include <cstring>
    #ifndef UNIX
        #include <sys/filio.h>
    #endif
    #ifdef __APPLE__
        // be sure to have TARGET_OS_MAC defined
        #include "TargetConditionals.h"
    #endif
#else
    #include <winsock2.h>
#endif

#include <cstdio>
#include <vector>
#include <functional>

namespace motion {
namespace utils {

// For getting host info
enum hostType { NAME, ADDRESS };
const int HOST_NAME_LENGTH = 64;

// so far we only consider the TCP socket, UDP will be added in later release
// const int MAX_RECV_LEN = 1048576;
const int MAX_RECV_LEN = 8096;
const int MAX_MSG_LEN = 1024;
const int PORTNUM = 1200;

/// 基类 for sockets. Sockets have at least an ID and a port.
/// The more specialized MotionSocketTCP must be used in applications.

class MotionApi MotionSocket {
  protected:
    /*
       only used when the socket is used for client communication
       once this is done, the next necessary call is setSocketId(int)
    */
    MotionSocket() {}
    void setSocketId(int socketFd) { socketId = socketFd; }

  protected:
    int portNumber;  // Socket port number
    int socketId;    // Socket file descriptor

    int blocking;  // Blocking flag
    int bindFlag;  // Binding flag

    struct sockaddr_in clientAddr;  // Address of the client that sent data

  public:
    MotionSocket(int);  // given a port number, create a socket

    virtual ~MotionSocket();

  public:
    // socket options : ON/OFF

    void setDebug(int);
    void setReuseAddr(int);
    void setKeepAlive(int);
    void setLingerOnOff(bool);
    void setLingerSeconds(int);
    void setSocketBlocking(int);

    // size of the send and receive buffer

    void setSendBufSize(int);
    void setReceiveBufSize(int);

    // retrieve socket option settings

    int getDebug();
    int getReuseAddr();
    int getKeepAlive();
    int getSendBufSize();
    int getReceiveBufSize();
    int getSocketBlocking() { return blocking; }
    int getLingerSeconds();
    bool getLingerOnOff();

    // returns the socket file descriptor
    int getSocketId() { return socketId; }

    // returns the port number
    int getPortNumber() { return portNumber; }

    // show the socket
    friend std::ostream& operator<<(std::ostream&, MotionSocket&);

  private:
// 获取 system error
#ifdef WINDOWS_XP
    void detectErrorOpenWinSocket(int*, std::string&);
    void detectErrorSetSocketOption(int*, std::string&);
    void detectErrorGetSocketOption(int*, std::string&);
#endif

#ifdef UNIX
    char* sGetError() { return strerror(errno); }
#endif
};

/// This is a specialized type of socket: the TCP socket.
/// It can be used to talk with third party applications
/// because it is frequent that other simulators (ex. Simulink)
/// support the TCP socket communication.

class MotionApi MotionSocketTCP : public MotionSocket {
  private:
#ifdef WINDOWS_XP
    // Windows NT version of the MSG_WAITALL option
    int XPrecieveMessage(std::string&);
#endif

  public:
    /*
       Constructor. used for creating instances dedicated to client
       communication:

       when accept() is successful, a socketId is generated and returned
       this socket id is then used to build a new socket using the following
       constructor, therefore, the next necessary call should be setSocketId()
       using this newly generated socket fd
    */
    MotionSocketTCP(){};
    ~MotionSocketTCP(){};

    /// 构造函数.  Used to create a new TCP socket given a port
    MotionSocketTCP(int portId) : MotionSocket(portId){};

    /// Send a std::string to the connected host.
    /// Note that the string size is handled automatically because there is
    /// a header that tells the length of the string in bytes.
    int sendMessage(std::string&);

    /// Receive a std::string from the connected host.
    /// Note that the string size is handled automatically because there is
    /// a header that tells the length of the string in bytes.
    int receiveMessage(std::string&);

    /// Send a std::vector<char> (a buffer of bytes) to the connected host,
    /// without the header as in SendMessage (so the receiver must know in advance
    /// the length of the buffer).
    int SendBuffer(std::vector<char>& source_buf  ///< source buffer
    );
    /// Receive a std::vector<char> (a buffer of bytes) from the connected host,
    /// without the header as in SendMessage (so one must know in advance
    /// the length of the buffer). If the receiving buffer size is not =bsize, it
    /// will be resized before receiving.
    int ReceiveBuffer(std::vector<char>& dest_buf,  ///< destination buffer - will be resized
                      int bsize                     ///< size in bytes of expected received buffer.
    );

    /// Binds the socket to an address and port number
    /// (a server call)
    void bindSocket();

    /// Accepts a connecting client.  The address of the connected client
    /// is stored in the parameter
    /// (a server call)
    MotionSocketTCP* acceptClient(std::string&);

    /// Listens to connecting clients,
    /// (a server call)
    void listenToClient(int numPorts = 5);

    /// Connects to the server, a client call
    virtual void connectToServer(std::string&, hostType);

  private:
    void detectErrorBind(int*, std::string&);
    void detectErrorSend(int*, std::string&);
    void detectErrorRecv(int*, std::string&);
    void detectErrorConnect(int*, std::string&);
    void detectErrorAccept(int*, std::string&);
    void detectErrorListen(int*, std::string&);
};

/// A single object of this class must be instantiated before using
/// all classes related to sockets, because it initializes some platform-specific
/// settings.
/// Delete it after you do not need sockets anymore.

class MotionApi MotionSocketFramework {
  public:
    MotionSocketFramework();
    ~MotionSocketFramework();
};

/// 类： exceptions that are thrown by TCP socket connections,
/// used for example when connecting with other sw for 协同仿真.

class MotionExceptionSocket : public MotionException {
  public:
    MotionExceptionSocket(int code, const std::string& what) : MotionException(what), errorCode(code){};

    // get socket error code in thrown exception
    int getErrCode() { return errorCode; }

    // std::string& getErrMsg() { return std::string(this->what()); }

    void response() {
        GetLog() << "TCP socket error: \n";
        GetLog() << "		==> error code: " << errorCode << "\n";
        GetLog() << "		==> error message: " << this->what() << "\n";
    }

  private:
    int errorCode;
};

/*
  Liyang Yu, Jan 9th, 2004, version 0.0

  this is to implement the domain and IP address resolution.

  3 cases are considered:

  1. a host name is given (a host name looks like "www.delta.com"), query
     the IP address of the host

  2. an IP address is given (an IP address looks like 10.6.17.184), query
     the host name

  in the above two cases, the IP address and the host name are the same thing:
  since IP address is hard to remember, they are usually aliased by a name, and this
  name is known as the host name.

  3. nothing is given. in other words, we don't know the host name or the IP address.
     in this case, the standard host name for the current processor is used
*/

/// 类： storing information about a TCP host
/// in socket communication, ex with an IP address.

class MotionApi MotionSocketHostInfo {
  private:
#ifdef UNIX
    char searchHostDB;  ///< search the host database flag
#endif

    struct hostent* hostPtr;  ///< Entry within the host address database

  public:
    /// 默认构造函数
    MotionSocketHostInfo();

    /// Retrieves the host entry based on the host name or address.
    MotionSocketHostInfo(const std::string& hostName, hostType type);

    /// 析构函数.  Closes the host entry database.
    ~MotionSocketHostInfo() {
#ifdef UNIX
        endhostent();
#endif
    }

#ifdef UNIX

    /// Retrieves the next host entry in the database.
    char getNextHost();

    /// Opens the host entry database.
    void openHostDb() {
        endhostent();
        searchHostDB = 1;
        sethostent(1);
    }

#endif

    /// Retrieves the hosts IP address in dot x.y.z.w notation.
    char* getHostIPAddress();

    /// Retrieves the hosts name.
    char* getHostName() { return hostPtr->h_name; }

  private:
#ifdef WINDOWS_XP
    void detectErrorGethostbyname(int*, std::string&);
    void detectErrorGethostbyaddr(int*, std::string&);
#endif
};

}  // namespace utils
}  // end namespace motion

#endif
