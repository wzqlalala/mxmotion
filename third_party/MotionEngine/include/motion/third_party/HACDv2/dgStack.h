#ifndef __dgStack__
#define __dgStack__

#include "dgTypes.h"

class dgStackBase
{
	protected:
	dgStackBase (hacd::HaI32 size);
	~dgStackBase ();

	const void *m_ptr;
};

inline dgStackBase::dgStackBase (hacd::HaI32 size)
{
	m_ptr = HACD_ALLOC(size_t (size));
}

inline dgStackBase::~dgStackBase ()
{
	HACD_FREE((void*)m_ptr);
}




template<class T>
class dgStack: public dgStackBase
{
	public:
	dgStack (hacd::HaI32 size);
	~dgStack ();
	hacd::HaI32 GetSizeInBytes() const;
	hacd::HaI32 GetElementsCount() const;
	
	T& operator[] (hacd::HaI32 entry);
	const T& operator[] (hacd::HaI32 entry) const;

	private:
	hacd::HaI32 m_size;
};

template<class T>
dgStack<T>::dgStack (hacd::HaI32 size)
	:dgStackBase (hacd::HaI32 (size * sizeof(T)))
{
	m_size = size;
}

template<class T>
dgStack<T>::~dgStack ()
{
}

template<class T>
hacd::HaI32 dgStack<T>::GetElementsCount() const
{
	return m_size;
}

template<class T>
hacd::HaI32 dgStack<T>::GetSizeInBytes() const
{
	return hacd::HaI32 (m_size * sizeof(T));
}
 

template<class T>
T& dgStack<T>::operator[] (hacd::HaI32 entry) 
{
	T *mem;

	HACD_ASSERT (entry >= 0);
	HACD_ASSERT ((entry < m_size) || ((m_size == 0) && (entry == 0)));

	mem = (T*) m_ptr;
	return mem[entry];
}

template<class T>
const T& dgStack<T>::operator[] (hacd::HaI32 entry) const
{
	T *mem;

	HACD_ASSERT (0);
	HACD_ASSERT (entry >= 0);
	HACD_ASSERT ((entry < m_size) || ((m_size == 0) && (entry == 0)));

	mem = (T*) m_ptr;
	return mem[entry];
}


#endif

