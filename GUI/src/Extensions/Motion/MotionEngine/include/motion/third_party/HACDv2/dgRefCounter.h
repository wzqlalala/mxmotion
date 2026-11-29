#ifndef __DGREF_COUNTER__
#define __DGREF_COUNTER__
#if defined( _WINDOWS )
#include <crtdbg.h>
#endif
class dgRefCounter
{
	public:
	dgRefCounter(void);
	int GetRef() const;
	int Release();
	void AddRef();

	protected:
	virtual ~dgRefCounter(void);

	private:
	int m_refCount;
};


inline dgRefCounter::dgRefCounter(void)
{
	m_refCount = 1;
}

inline dgRefCounter::~dgRefCounter(void)
{
	HACD_ASSERT (m_refCount <= 1);
}


inline int dgRefCounter::GetRef() const
{
	return m_refCount;
}

inline int dgRefCounter::Release()
{
	m_refCount --;
	if (!m_refCount) {
		delete this;
		return 0;
	}
	return m_refCount;
}

inline void dgRefCounter::AddRef()
{
	m_refCount ++;
}

#endif
