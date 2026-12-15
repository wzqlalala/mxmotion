#ifndef BT_GENERIC_POOL_ALLOCATOR_H
#define BT_GENERIC_POOL_ALLOCATOR_H

#include <limits.h>
#include <stdio.h>
#include <string.h>
#include "LinearMath/cbtAlignedAllocator.h"

#define BT_UINT_MAX UINT_MAX
#define BT_DEFAULT_MAX_POOLS 16

//! Generic Pool class
class cbtGenericMemoryPool
{
public:
	unsigned char *m_pool;      //[m_element_size*m_max_element_count];
	size_t *m_free_nodes;       //[m_max_element_count];//! free nodes
	size_t *m_allocated_sizes;  //[m_max_element_count];//! Number of elements allocated per node
	size_t m_allocated_count;
	size_t m_free_nodes_count;

protected:
	size_t m_element_size;
	size_t m_max_element_count;

	size_t allocate_from_free_nodes(size_t num_elements);
	size_t allocate_from_pool(size_t num_elements);

public:
	void init_pool(size_t element_size, size_t element_count);

	void end_pool();

	cbtGenericMemoryPool(size_t element_size, size_t element_count)
	{
		init_pool(element_size, element_count);
	}

	~cbtGenericMemoryPool()
	{
		end_pool();
	}

	inline size_t get_pool_capacity()
	{
		return m_element_size * m_max_element_count;
	}

	inline size_t gem_element_size()
	{
		return m_element_size;
	}

	inline size_t get_max_element_count()
	{
		return m_max_element_count;
	}

	inline size_t get_allocated_count()
	{
		return m_allocated_count;
	}

	inline size_t get_free_positions_count()
	{
		return m_free_nodes_count;
	}

	inline void *get_element_data(size_t element_index)
	{
		return &m_pool[element_index * m_element_size];
	}

	//! Allocates memory in pool
	/*!
	\param size_bytes size in bytes of the buffer
	*/
	void *allocate(size_t size_bytes);

	bool freeMemory(void *pointer);
};

//! Generic Allocator with pools
/*!
General purpose Allocator which can create Memory Pools dynamiacally as needed.
*/
class cbtGenericPoolAllocator
{
protected:
	size_t m_pool_element_size;
	size_t m_pool_element_count;

public:
	cbtGenericMemoryPool *m_pools[BT_DEFAULT_MAX_POOLS];
	size_t m_pool_count;

	inline size_t get_pool_capacity()
	{
		return m_pool_element_size * m_pool_element_count;
	}

protected:
	// creates a pool
	cbtGenericMemoryPool *push_new_pool();

	void *failback_alloc(size_t size_bytes);

	bool failback_free(void *pointer);

public:
	cbtGenericPoolAllocator(size_t pool_element_size, size_t pool_element_count)
	{
		m_pool_count = 0;
		m_pool_element_size = pool_element_size;
		m_pool_element_count = pool_element_count;
	}

	virtual ~cbtGenericPoolAllocator();

	//! Allocates memory in pool
	/*!
	\param size_bytes size in bytes of the buffer
	*/
	void *allocate(size_t size_bytes);

	bool freeMemory(void *pointer);
};

void *cbtPoolAlloc(size_t size);
void *cbtPoolRealloc(void *ptr, size_t oldsize, size_t newsize);
void cbtPoolFree(void *ptr);

#endif
