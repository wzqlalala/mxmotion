#ifndef BT_HASHED_SIMPLE_PAIR_CACHE_H
#define BT_HASHED_SIMPLE_PAIR_CACHE_H

#include "LinearMath/cbtAlignedObjectArray.h"

const int BT_SIMPLE_NULL_PAIR = 0xffffffff;

struct cbtSimplePair
{
	cbtSimplePair(int indexA, int indexB)
		: m_indexA(indexA),
		  m_indexB(indexB),
		  m_userPointer(0)
	{
	}

	int m_indexA;
	int m_indexB;
	union {
		void* m_userPointer;
		int m_userValue;
	};
};

typedef cbtAlignedObjectArray<cbtSimplePair> cbtSimplePairArray;

#ifdef BT_DEBUG_COLLISION_PAIRS
extern int gOverlappingSimplePairs;
extern int gRemoveSimplePairs;
extern int gAddedSimplePairs;
extern int gFindSimplePairs;
#endif  //BT_DEBUG_COLLISION_PAIRS

class cbtHashedSimplePairCache
{
	cbtSimplePairArray m_overlappingPairArray;

protected:
	cbtAlignedObjectArray<int> m_hashTable;
	cbtAlignedObjectArray<int> m_next;

public:
	cbtHashedSimplePairCache();
	virtual ~cbtHashedSimplePairCache();

	void removeAllPairs();

	virtual void* removeOverlappingPair(int indexA, int indexB);

	// Add a pair and return the new pair. If the pair already exists,
	// no new pair is created and the old one is returned.
	virtual cbtSimplePair* addOverlappingPair(int indexA, int indexB)
	{
#ifdef BT_DEBUG_COLLISION_PAIRS
		gAddedSimplePairs++;
#endif

		return internalAddPair(indexA, indexB);
	}

	virtual cbtSimplePair* getOverlappingPairArrayPtr()
	{
		return &m_overlappingPairArray[0];
	}

	const cbtSimplePair* getOverlappingPairArrayPtr() const
	{
		return &m_overlappingPairArray[0];
	}

	cbtSimplePairArray& getOverlappingPairArray()
	{
		return m_overlappingPairArray;
	}

	const cbtSimplePairArray& getOverlappingPairArray() const
	{
		return m_overlappingPairArray;
	}

	cbtSimplePair* findPair(int indexA, int indexB);

	int GetCount() const { return m_overlappingPairArray.size(); }

	int getNumOverlappingPairs() const
	{
		return m_overlappingPairArray.size();
	}

private:
	cbtSimplePair* internalAddPair(int indexA, int indexB);

	void growTables();

	SIMD_FORCE_INLINE bool equalsPair(const cbtSimplePair& pair, int indexA, int indexB)
	{
		return pair.m_indexA == indexA && pair.m_indexB == indexB;
	}

	SIMD_FORCE_INLINE unsigned int getHash(unsigned int indexA, unsigned int indexB)
	{
		unsigned int key = indexA | (indexB << 16);
		// Thomas Wang's hash

		key += ~(key << 15);
		key ^= (key >> 10);
		key += (key << 3);
		key ^= (key >> 6);
		key += ~(key << 11);
		key ^= (key >> 16);
		return key;
	}

	SIMD_FORCE_INLINE cbtSimplePair* internalFindPair(int proxyIdA, int proxyIdB, int hash)
	{
		int index = m_hashTable[hash];

		while (index != BT_SIMPLE_NULL_PAIR && equalsPair(m_overlappingPairArray[index], proxyIdA, proxyIdB) == false)
		{
			index = m_next[index];
		}

		if (index == BT_SIMPLE_NULL_PAIR)
		{
			return NULL;
		}

		cbtAssert(index < m_overlappingPairArray.size());

		return &m_overlappingPairArray[index];
	}
};

#endif  //BT_HASHED_SIMPLE_PAIR_CACHE_H
