#ifndef MOTION_STREAM_H
#define MOTION_STREAM_H

#include <cstdio>
#include <cstring>
#include <cassert>
#include <cstdlib>
#include <iostream>
#include <fstream>
#include <vector>
#include <ios>

#include "motion/core/Exception.h"
#include "motion/core/ApiCE.h"

namespace motion {
/// Ugly hack added by hammad to get code to compile on osx.
/// Compiler had trouble finding the create function,
/// adding include to MotionClassRegister made other things break in MotionLog so I couldn't do that....
template <class T>
void create(std::string cls_name, T** ppObj);

///
/// This is a base class for input/output (streaming)
///

class MotionApi MotionStream {
  public:
    /// Modes for Motion files (the ch-modes) - obsolete -
    enum eChMode {
        CHFILE_NORMAL = 0,  ///< writes/reads as a normal file
        CHFILE_NOWRITE,     ///< force do not write even if in w or wb (write mode)
        CHFILE_SAFEWRITE,   ///< safe writing (obsolete)
        CHFILE_OPENLATER,   ///< creates the file only as soon as first writing is attempted
    };

    /// Errors for Motion files (the ch-modes)
    enum eMotionStreamError {
        CHSTREAM_OK = 0,  ///< write/read operation successfull
        CHSTREAM_EOF,     ///< end of file
        CHSTREAM_FAIL,    ///< operation failed
    };

  protected:
    //
    // DATA
    //
};

///
/// This is a base class for all OUTPUT streams.
/// Does nothing special - it must be implemented by child classes
///

class MotionApi MotionStreamOut : public MotionStream {
  public:
    MotionStreamOut();

    virtual ~MotionStreamOut();

  protected:
    /// Outputs a raw chunk of data, from pointer 'data' up to 'n'
    /// chars (bytes).
    /// NOTE! Inherited class could override only this function to have
    /// everything working, for example to output into a message box,
    /// or to sockets, etc..
    virtual void Output(const char* data, size_t n) = 0;
};

///
/// This is a base class for all INPUT streams.
/// Does nothing special - it must be implemented by child classes
///

class MotionApi MotionStreamIn : public MotionStream {
  public:
    MotionStreamIn();

    virtual ~MotionStreamIn();

    /// Returns true if end of stream reached.
    /// Child classes should implement it.
    virtual bool End_of_stream() const { return true; }

  protected:
    /// Inputs a raw chunk of data, from pointer 'data' up to 'n'
    /// chars (bytes).
    /// NOTE! Inherited class could override only this function to have
    /// everything working, for example to output into a message box,
    /// or to sockets, etc..
    virtual void Input(char* data, size_t n) = 0;
};

///
/// This is a base class for all ASCII OUTPUT streams, in the
/// sense that number are formatted into readable strings, etc.
/// Defines some << operators from basic
/// types, converting all them into calls to the Output() function.
/// Also, defines the Format() function, which can be used a bit
/// like the printf formatting.
/// At least some inherited class should be used by the user in
/// order to get some practical effect (file saving, etc.)
///

class MotionApi MotionStreamOutAscii : public MotionStreamOut {
  protected:
    char number_format[10];
    char comment_trailer[10];

  public:
    MotionStreamOutAscii();

    virtual ~MotionStreamOutAscii();

    //  Operators

    /// Generic << operator for all classes which implement serialization
    /// by means of a method named  'void StreamOUT(MotionStreamOutAscii&)'

    MotionStreamOutAscii& operator<<(bool bVal);
    MotionStreamOutAscii& operator<<(char tch);
    MotionStreamOutAscii& operator<<(const int nVal);
    MotionStreamOutAscii& operator<<(const double dVal);
    MotionStreamOutAscii& operator<<(const float dVal);
    MotionStreamOutAscii& operator<<(unsigned int unVal);
    MotionStreamOutAscii& operator<<(char* str);
    MotionStreamOutAscii& operator<<(const char* str);
    MotionStreamOutAscii& operator<<(std::string& str);
    MotionStreamOutAscii& operator<<(unsigned long unVal);
    MotionStreamOutAscii& operator<<(unsigned long long unVal);

    ///***OBSOLETE*** use MotionArchive << operator and ArchiveOUT()
    template <class T>
    MotionStreamOutAscii& operator<(T obj) {
        obj.StreamOUT(*this);
        return *this;
    }

    /// Output the log message in form of a formatted string, like in printf()
    virtual void Format(char* formatString, ...);

    /// Set the formatting string (ex "%f" or "%g" etc.) for float->text conversion
    void SetNumFormat(const char* mf) {
        if (strlen(mf) < 10)
            strcpy(number_format, mf);
    }
    char* GetNumFormat() { return number_format; }
    /// Set the trailer symbol before each comment (example: "#" , or "//" etc.)
    void SetCommentTrailer(char* mt) {
        if (strlen(mt) < 10)
            strcpy(comment_trailer, mt);
    }

    /// Outputs carriage return
    void CR() { *this << "\n"; };

    /// Output tab
    void TAB() { *this << "\t"; };

    /// Output comment with preceding trailer (ex #)
    void Comment(char m_string[]) {
        TAB();
        TAB();
        TAB();
        *this << comment_trailer << m_string;
        CR();
    }
    /// Output a separation bar in Ascii file
    void Bar() { *this << comment_trailer << "#------------------------------------------------------------ \n"; };
};

///
/// This is a base class for all ASCII INPUT streams, in the
/// sense that number are formatted into readable strings, etc.
/// Defines some << operators from basic
/// types, converting all them into calls to the Input() function.
/// At least some inherited class should be used by the user in
/// order to get some practical effect (file loading, etc.)
///

class MotionApi MotionStreamInAscii : public MotionStreamIn {
  protected:
    char number_format[10];

  public:
    MotionStreamInAscii();

    virtual ~MotionStreamInAscii();

    //  Operators

    virtual MotionStreamInAscii& operator>>(bool& bVal);
    virtual MotionStreamInAscii& operator>>(char& tch);
    virtual MotionStreamInAscii& operator>>(int& nVal);
    virtual MotionStreamInAscii& operator>>(double& dVal);
    virtual MotionStreamInAscii& operator>>(float& dVal);
    virtual MotionStreamInAscii& operator>>(unsigned int& unVal);
    virtual MotionStreamInAscii& operator>>(char* str);
    virtual MotionStreamInAscii& operator>>(std::string& str);

    /// Set the formatting string (ex "%f" or "%g" etc.) for text->float conversion
    void SetNumFormat(const char* mf) {
        if (strlen(mf) < 10)
            strcpy(number_format, mf);
    }
};

/// Templated function for swapping bytes of objects of type 'T',
/// in general fo whatever T type. This is used for cross-platform
/// compatibility when sharing objects between big-endian and little-endian
/// memory models, depending on the microprocessor type.

template <class T>
inline void StreamSwapBytes(T* ptData) {
    char* acBytes = (char*)ptData;
    int iSize = (int)(sizeof(T));
    int iSizeM1 = iSize - 1;
    int iHSize = iSize / 2;
    for (int i0 = 0, i1 = iSizeM1; i0 < iHSize; i0++, i1--) {
        char cSave = acBytes[i0];
        acBytes[i0] = acBytes[i1];
        acBytes[i1] = cSave;
    }
}

///
/// 基类 for streams (either in or out) based on
/// binary formats.
///   This class implements a basic functionality
/// about platform-independent treatment of data (the
/// big-endian/little-endian issue).
///   Also this class implements functionality to avoid
/// storing multiple times the same object (persistent
/// data archive).
///

class MotionApi MotionBinaryArchive {
  protected:
    bool big_endian_machine;

    /// vector of pointers to stored/retrieved objects,
    /// to avoid saving duplicates or deadlocks
    std::vector<void*> objects_pointers;

  public:
    MotionBinaryArchive();

    virtual ~MotionBinaryArchive();

    /// Returns true if the machine where the code runs
    /// has big endian byte ordering, returns false otherwise.
    bool IsBigEndianMachine();

    /// Reinitialize the vector of pointers to loaded/saved objects
    void Init() {
        big_endian_machine = IsBigEndianMachine();
        objects_pointers.clear();
        objects_pointers.push_back(NULL);
    }
    /// Put a pointer in pointer vector, but only if it
    /// was not previously inserted. Returns position of pointer
    /// if already existing, otherwise -1.
    int PutPointer(void* object) {
        for (size_t i = 0; i < objects_pointers.size(); ++i) {
            if (objects_pointers[i] == object)
                return (int)i;
        }
        // wasn't in list.. add to it
        objects_pointers.push_back(object);

        return -1;
    }
};

///
/// This is a base class for all BINARY OUTPUT streams, in a way such
/// that the stream is platform independent (see the 'little endian' stuff
/// in 'floating point to persistent data' topics..)
/// Defines some << operators from basic
/// types, converting all them into calls to the Output() function.
/// At least some inherited class should be used by the user in
/// order to get some practical effect (file saving, etc.)
///

class MotionApi MotionStreamOutBinary : public MotionStreamOut, public MotionBinaryArchive {
  private:
  public:
    MotionStreamOutBinary();

    virtual ~MotionStreamOutBinary();

    //  Operators

    /// Generic << operator for all classes which implement serialization
    /// by means of a method named  'void StreamOUT(MotionStreamOutBinary&)'
    ///***OBSOLETE*** use MotionArchive << operator and ArchiveOUT()
    template <class T>
    MotionStreamOutBinary& operator<(T& obj) {
        obj.StreamOUT(*this);
        return *this;
    }

    /// Specialized operators for basic primitives (numbers like long,
    /// double, int. etc., and booleans)
    /// Handle byte ordering issues in little.endian/big.endian representations,
    /// for cross platform portability.
    MotionStreamOutBinary& operator<<(char Val);
    MotionStreamOutBinary& operator<<(bool Val);
    MotionStreamOutBinary& operator<<(int Val);
    MotionStreamOutBinary& operator<<(unsigned int Val);
    MotionStreamOutBinary& operator<<(double Val);
    MotionStreamOutBinary& operator<<(float Val);
    MotionStreamOutBinary& operator<<(std::string& str);
    MotionStreamOutBinary& operator<<(long Val);
    MotionStreamOutBinary& operator<<(unsigned long Val);
    MotionStreamOutBinary& operator<<(unsigned long long Val);

    /// Specialized operator for C strings.
    MotionStreamOutBinary& operator<<(const char* str);
    MotionStreamOutBinary& operator<<(char* str);

    /// Generic operator for binary streaming of generic objects.
    /// WARNING!!! raw byte streaming! If class 'T' contains double,
    /// int, long, etc, these may give problems when loading on another
    /// platform which has big-endian ordering, if generated on a little-endian platform...
    template <class T>
    void GenericBinaryOutput(T& ogg) {
        // from object to stream, all bytes of objects of 'T' type
        this->Output((char*)&ogg, sizeof(T));
    }

    /// Stores an object, given the pointer, into the archive.
    /// This function can be used to serialize objects from
    /// nontrivial class trees, where at load time one may wonder
    /// which was the class type of the saved object.
    /// Note: the object must be load with MotionStreamInBinary::AbstractReadCreate()
    /// Also, the AbstractWrite()-AbstractReadCreate() mechanism avoids
    /// storing/creating multiple times the shared objects.
    /// Supports only objects with Motion RTTI and serializer member StreamOUT().
    ///***OBSOLETE*** use MotionArchive << operator
    template <class t>
    t* AbstractWrite(t* pObj) {
        int pos = PutPointer(pObj);

        if (pos == -1) {
            // New Object, we have to full serialize it
            std::string str = pObj->FactoryNameTag();
            *this << str;   // serialize class type
            *this < *pObj;  // serialize data
        } else {
            // Object already in list. Only store position
            std::string str = "NULL";
            *this << str;  // serialize 'this was already saved' info
            *this << pos;  // serialize position in pointers vector
        }

        return pObj;
    }

    /// Stores an object, given the pointer, into the archive.
    /// This function can be used to serialize objects from
    /// nontrivial class trees, where at load time one may wonder
    /// which was the class type of the saved object.
    /// Note: the object must be load with MotionStreamInBinary::AbstractReadCreate()
    /// Also, the AbstractWrite()-AbstractReadCreate() mechanism avoids
    /// storing/creating multiple times the shared objects.
    /// Supports only objects with Motion RTTI and serializer member StreamOUT().
    ///***OBSOLETE*** use MotionArchive << operator
    template <class t>
    t* AbstractWriteAll(t* pObj) {
        int pos = PutPointer(pObj);

        if (pos == -1) {
            // New Object, we have to full serialize it
            std::string str = pObj->FactoryNameTag();
            *this << str;               // serialize class type
            pObj->StreamOUTall(*this);  // serialize data
        } else {
            // Object already in list. Only store position
            std::string str = "NULL";
            *this << str;  // serialize 'this was already saved' info
            *this << pos;  // serialize position in pointers vector
        }

        return pObj;
    }

    /// Some objects may write class version at the beginning
    /// of the streamed data, using this function.
    void VersionWrite(int mver);
};

///
/// This is a base class for all BINARY INPUT streams, in a way such
/// that the stream is platform independent (see the 'little endian' stuff
/// in 'floating point to persistent data' topics..)
/// Defines some << operators from basic
/// types, converting all them into calls to the Output() function.
/// At least some inherited class should be used by the user in
/// order to get some practical effect (file saving, etc.)
///

class MotionApi MotionStreamInBinary : public MotionStreamIn, public MotionBinaryArchive {
  private:
  public:
    MotionStreamInBinary();

    virtual ~MotionStreamInBinary();

    //  Operators

    /// Generic >> operator for all classes which implement serialization
    /// by means of a method named  'void StreamIN(MotionStreamInBinary&)'
    template <class T>
    MotionStreamInBinary& operator>>(T& obj) {
        obj.StreamIN(*this);
        return *this;
    }

    /// Specialized operators for basic primitives (numbers like long,
    /// double, int. etc., and booleans)
    /// Handle byte ordering issues in little.endian/big.endian representations,
    /// for cross platform portability.
    MotionStreamInBinary& operator>>(char& Val);
    MotionStreamInBinary& operator>>(bool& Val);
    MotionStreamInBinary& operator>>(int& Val);
    MotionStreamInBinary& operator>>(unsigned int& Val);
    MotionStreamInBinary& operator>>(double& Val);
    MotionStreamInBinary& operator>>(float& Val);
    MotionStreamInBinary& operator>>(long& Val);
    MotionStreamInBinary& operator>>(unsigned long& Val);
    MotionStreamInBinary& operator>>(unsigned long long& Val);
    MotionStreamInBinary& operator>>(std::string& str);

    /// Specialized operator for C strings
    MotionStreamInBinary& operator>>(char* str);

    /// Generic operator for raw binary streaming of generic objects
    /// WARNING!!! raw byte streaming! If class 'T' contains double,
    /// int, long, etc, these may give problems when loading on another
    /// platform which has big-endian ordering, if generated on a little-endian platform...
    template <class T>
    void GenericBinaryInput(T& ogg) {
        // from stream to object, all bytes of objects of 'T' type
        this->Input((char*)&ogg, sizeof(T));
    }

    /// Extract an object from the archive, and assignes the pointer to it.
    /// This function can be used to load objects whose class is not
    /// known in advance (anyway, assuming the class had been registered
    /// with Motion class factory registration). It _creates_ the object
    /// of the proper downcasted class, and deserializes it.
    /// Note: the object must be saved with MotionStreamOutBinary::AbstractWrite()
    /// Also, the AbstractWrite()-AbstractReadCreate() mechanism avoids
    /// storing/creating multiple times the shared objects.
    /// Supports only objects with Motion RTTI and serializer member StreamIN().
    template <class t>
    t* AbstractReadCreate(t** mObj) {
        std::string cls_name;
        *mObj = NULL;

        // 1) Read name of class (Motion RTTI type id)
        *this >> cls_name;

        if (cls_name != "NULL") {
            // 2) Dynamically create using class factory
            motion::create(cls_name, mObj);

            if ((*mObj) != NULL) {
                objects_pointers.push_back(*mObj);
                // 3) Deserialize
                *this >> **mObj;
            } else {
                throw(MotionException("Stream cannot create object"));
            }
        } else {
            int pos = 0;
            // 2b) Was a shared object: just get the pointer to already-retrieved
            *this >> pos;

            *mObj = static_cast<t*>(objects_pointers[pos]);
        }

        return *mObj;
    }

    /// Extract an object from the archive, and assigns the pointer to it.
    /// This function can be used to load objects whose class is not
    /// known in advance (anyway, assuming the class had been registered
    /// with Motion class factory registration). It _creates_ the object
    /// of the proper downcasted class, and deserializes it.
    /// Note: the object must be saved with MotionStreamOutBinary::AbstractWrite()
    /// Also, the AbstractWrite()-AbstractReadCreate() mechanism avoids
    /// storing/creating multiple times the shared objects.
    /// Supports only objects with Motion RTTI and serializer member StreamIN().
    template <class t>
    t* AbstractReadAllCreate(t** mObj) {
        std::string cls_name;
        *mObj = NULL;

        // 1) Read name of class (Motion RTTI type id)
        *this >> cls_name;

        if (cls_name != "NULL") {
            // 2) Dynamically create using class factory
            create(cls_name, mObj);

            if ((*mObj) != NULL) {
                objects_pointers.push_back(*mObj);
                // 3) Deserialize
                (*mObj)->StreamINall(*this);
                //*this >> **mObj;
            } else {
                throw(MotionException("Stream cannot create object"));
            }
        } else {
            int pos = 0;
            // 2b) Was a shared object: just get the pointer to already-retrieved
            *this >> pos;

            *mObj = static_cast<t*>(objects_pointers[pos]);
        }

        return *mObj;
    }

    /// Some objects may write class version at the beginning
    /// of the streamed data, they can use this function to read class from stream.
    int VersionRead();
};

///
/// This is a base class for typical output on system's file,
/// on a disk, using the typical C++ 'fstream' handler.
///

class MotionApi MotionStreamFile {
  private:
    /// Handler to a C++ file
    std::fstream file;
    /// The file name
    char name[180];

  public:
    /// Creates a system file, like the C++ fstream, and opens it,
    /// given filename on disk, and the opening mode (ex: std::ios::out or
    /// std::ios::in)
    MotionStreamFile(const char* filename, std::ios::openmode mmode);

    /// Destruction means that the file stream is also closed.
    virtual ~MotionStreamFile();

    /// Synchronizes the associated stream buffer with its controlled output
    /// sequence
    virtual void Flush();

    /// Writes to file, up to n chars.
    /// If does not succeed, throws exception.
    virtual void Write(const char* data, size_t n);

    /// Reads from file, up to n chars.
    /// If does not succeed, throws exception.
    virtual void Read(char* data, size_t n);

    /// Returns true if end of stream reached.
    virtual bool End_of_stream() const { return file.eof(); }

    /// Reference to fstream encapsulated here.
    std::fstream& GetFstream() { return file; }
};

///
/// This is a wrapper for already-opened std::ostream
/// output streams (like std::cout or similar)
///

class MotionApi MotionStreamOstreamWrapper {
  private:
    /// Handler to a C++ file
    std::ostream* afile;

  public:
    /// Creates a wrapper for an already existing, already opened,
    /// ostream, given the pointer to that ostream.
    MotionStreamOstreamWrapper(std::ostream* mfile);

    /// Deleting this stream wrapper does not delete nor closes
    /// the wrapped ostream!
    virtual ~MotionStreamOstreamWrapper();

    /// Writes raw data to file, up to n chars.
    /// If does not succeed, throws exception.
    virtual void Write(const char* data, size_t n);

    /// Returns true if end of stream reached.
    virtual bool End_of_stream() const { return afile->eof(); }

    /// Reference to ostream encapsulated here.
    std::ostream* GetOstream() const { return afile; }
};

///
/// This is a wrapper for already-opened std::istream
/// input streams
///

class MotionApi MotionStreamIstreamWrapper {
  private:
    /// Handler to a C++ stream
    std::istream* afile;

  public:
    /// Creates a wrapper for an already existing, already opened,
    /// istream, given the pointer to that istream.
    MotionStreamIstreamWrapper(std::istream* mfile);

    /// Deleting this stream wrapper does not delete nor closes
    /// the wrapped istream!
    virtual ~MotionStreamIstreamWrapper();

    /// Reads from stream, up to n chars.
    /// If does not succeed, throws exception.
    virtual void Read(char* data, size_t n);

    /// Returns true if end of stream reached.
    virtual bool End_of_stream() const { return afile->eof(); }

    /// Reference to istream encapsulated here.
    std::istream* GetIstream() { return afile; }
};

///
/// This is a wrapper for a std::vector<char> (buffer of chars)
///

class MotionApi MotionStreamVectorWrapper {
  private:
    /// Handler to a C++ stream
    std::vector<char>* vbuffer;
    int pos;

  public:
    /// Creates a wrapper for an already existing std::vector<char>,
    /// given the pointer to that vector.
    MotionStreamVectorWrapper(std::vector<char>* mchars);

    /// Deleting this wrapper does not delete nor closes
    /// the wrapped buffer!
    virtual ~MotionStreamVectorWrapper();

    /// Reads from vector, up to n chars.
    /// If does not succeed, throws exception.
    virtual void Read(char* data, size_t n);

    /// Writes raw data to vector, up to n chars.
    /// If does not succeed, throws exception.
    virtual void Write(const char* data, size_t n);

    /// Returns true if end of stream (end of vector) reached.
    virtual bool End_of_stream() const;

    /// Direct reference to std::vector<char> encapsulated here.
    std::vector<char>* GetVector() { return vbuffer; }

    /// Rewind read position to char number (0= beginning).
    /// Write position is always at the end (append).
    void Seek(int position) { pos = position; }
};

///
/// This is a specialized class for BINARY output to wrapped std::ostream,
///

class MotionApi MotionStreamOutBinaryStream : public MotionStreamOstreamWrapper, public MotionStreamOutBinary {
  public:
    MotionStreamOutBinaryStream(std::ostream* mfile) : MotionStreamOstreamWrapper(mfile), MotionStreamOutBinary(){};
    virtual ~MotionStreamOutBinaryStream(){};

    virtual bool End_of_stream() const override { return MotionStreamOstreamWrapper::End_of_stream(); }

  private:
    virtual void Output(const char* data, size_t n) override { MotionStreamOstreamWrapper::Write(data, n); }
};

///
/// This is a specialized class for BINARY input from wrapped std::istream,
///

class MotionApi MotionStreamInBinaryStream : public MotionStreamIstreamWrapper, public MotionStreamInBinary {
  public:
    MotionStreamInBinaryStream(std::istream* mfile) : MotionStreamIstreamWrapper(mfile), MotionStreamInBinary(){};
    virtual ~MotionStreamInBinaryStream(){};

    virtual bool End_of_stream() const override { return MotionStreamIstreamWrapper::End_of_stream(); }

  private:
    virtual void Input(char* data, size_t n) override { MotionStreamIstreamWrapper::Read(data, n); }
};

///
/// This is a specialized class for BINARY output to wrapped std::vector<char>,
///

class MotionApi MotionStreamOutBinaryVector : public MotionStreamVectorWrapper, public MotionStreamOutBinary {
  public:
    MotionStreamOutBinaryVector(std::vector<char>* mchars) : MotionStreamVectorWrapper(mchars), MotionStreamOutBinary(){};
    virtual ~MotionStreamOutBinaryVector(){};

    virtual bool End_of_stream() const override { return MotionStreamVectorWrapper::End_of_stream(); }

  private:
    virtual void Output(const char* data, size_t n) override { MotionStreamVectorWrapper::Write(data, n); }
};

///
/// This is a specialized class for BINARY input from wrapped std::vector<char>,
///

class MotionApi MotionStreamInBinaryVector : public MotionStreamVectorWrapper, public MotionStreamInBinary {
  public:
    MotionStreamInBinaryVector(std::vector<char>* mchars) : MotionStreamVectorWrapper(mchars), MotionStreamInBinary(){};
    virtual ~MotionStreamInBinaryVector(){};

    virtual bool End_of_stream() const override { return MotionStreamVectorWrapper::End_of_stream(); }

  private:
    virtual void Input(char* data, size_t n) override { MotionStreamVectorWrapper::Read(data, n); }
};

///
/// This is a specialized class for ASCII output to wrapped std::vector<char>,
///

class MotionApi MotionStreamOutAsciiVector : public MotionStreamVectorWrapper, public MotionStreamOutAscii {
  public:
    MotionStreamOutAsciiVector(std::vector<char>* mchars) : MotionStreamVectorWrapper(mchars), MotionStreamOutAscii(){};
    virtual ~MotionStreamOutAsciiVector(){};

    virtual bool End_of_stream() const override { return MotionStreamVectorWrapper::End_of_stream(); }

  private:
    virtual void Output(const char* data, size_t n) override { MotionStreamVectorWrapper::Write(data, n); }
};

///
/// This is a specialized class for ASCII input from wrapped std::vector<char>,
///

class MotionApi MotionStreamInAsciiVector : public MotionStreamVectorWrapper, public MotionStreamInAscii {
  public:
    MotionStreamInAsciiVector(std::vector<char>* mchars) : MotionStreamVectorWrapper(mchars), MotionStreamInAscii(){};
    virtual ~MotionStreamInAsciiVector(){};

    virtual bool End_of_stream() const override { return MotionStreamVectorWrapper::End_of_stream(); }

  private:
    virtual void Input(char* data, size_t n) override { MotionStreamVectorWrapper::Read(data, n); }
};

///
/// This is a specialized class for BINARY output on system's file,
///

class MotionApi MotionStreamOutBinaryFile : public MotionStreamFile, public MotionStreamOutBinary {
  public:
    MotionStreamOutBinaryFile(const char* filename, std::ios::openmode mmode = std::ios::trunc);  // trunc or app
    virtual ~MotionStreamOutBinaryFile();

  private:
    virtual void Output(const char* data, size_t n) { MotionStreamFile::Write(data, n); }
};

///
/// This is a specialized class for ASCII output on system's file,
///

class MotionApi MotionStreamOutAsciiFile : public MotionStreamFile, public MotionStreamOutAscii {
  public:
    MotionStreamOutAsciiFile(const char* filename, std::ios::openmode mmode = std::ios::trunc);  // trunc or app);
    virtual ~MotionStreamOutAsciiFile();

  private:
    virtual void Output(const char* data, size_t n) { MotionStreamFile::Write(data, n); }
};

///
/// This is a specialized class for BINARY input on system's file,
///

class MotionApi MotionStreamInBinaryFile : public MotionStreamFile, public MotionStreamInBinary {
  public:
    MotionStreamInBinaryFile(const char* filename);
    virtual ~MotionStreamInBinaryFile();

    virtual bool End_of_stream() const override { return MotionStreamFile::End_of_stream(); }

  private:
    virtual void Input(char* data, size_t n) override { MotionStreamFile::Read(data, n); }
};

///
/// This is a specialized class for ASCII input on system's file,
///

class MotionApi MotionStreamInAsciiFile : public MotionStreamFile, public MotionStreamInAscii {
  public:
    MotionStreamInAsciiFile(const char* filename);
    virtual ~MotionStreamInAsciiFile();

    virtual bool End_of_stream() const override { return MotionStreamFile::End_of_stream(); }

  private:
    virtual void Input(char* data, size_t n) override { MotionStreamFile::Read(data, n); }
};

}  // end namespace motion

#endif
