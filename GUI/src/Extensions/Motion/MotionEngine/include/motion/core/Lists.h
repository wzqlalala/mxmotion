#ifndef MOTION_LISTS_H
#define MOTION_LISTS_H

#include <cstdlib>
#include <memory.h>

namespace motion {

//////////////////////////////////////////////////////////////////
//
// GENERIC LISTS AND NODES
// ***OBSOLETE***

/// Node for linked list.
/// This will be used by MotionList<>

template <class dt>
class MotionNode {
  public:
    dt* data;      ///< pointer to data
    MotionNode* prev;  ///< previous node
    MotionNode* next;  ///< next node

    /// Constructor for node
    MotionNode() {
        data = NULL;
        next = prev = NULL;
    };

    /// Constructor for node
    MotionNode(dt* mydata) {
        data = mydata;
        next = prev = NULL;
    };

    //~Ch_node();
};

///
/// Class for linked list.
///
/// This linked list class can be used to
/// build lists of pointers to objects.
/// This has a different meaning from STL
/// lists (which are lists of objects), because ours
/// can manage the deletion of all pointed objects.
///

template <class dt>
class MotionList {
  private:
    MotionNode<dt>* head;
    MotionNode<dt>* tail;

  public:
    /// Constructor
    MotionList();
    /// Deletion
    ~MotionList();

    /// 返回 data at the head of the list
    dt* GetHeadData() {
        if (head)
            return head->data;
        else
            return NULL;
    }

    /// 返回 data at the tail of the list
    dt* GetTailData() {
        if (tail)
            return tail->data;
        else
            return NULL;
    }

    /// 返回 head node
    MotionNode<dt>* GetHead() { return head; }

    /// 返回 tail node
    MotionNode<dt>* GetTail() { return tail; }

    /// 返回一个 node at given position in list. Returns null
    /// if num exceeds num of nodes. Note: num=1 gets first	element,
    MotionNode<dt>* GetNum(int num);

    /// Insert data at the head of the list
    void AddHead(dt* mdata);

    /// Insert data at the tail of the list
    void AddTail(dt* mdata);

    /// Removes the head of list.
    bool RemHead();

    /// Removes the tail of list.
    bool RemTail();

    void InsertAfter(MotionNode<dt>* mnode, MotionNode<dt>* newnode);
    void InsertBefore(MotionNode<dt>* mnode, MotionNode<dt>* newnode);
    void InsertAfter(MotionNode<dt>* mnode, dt* mdata);
    void InsertBefore(MotionNode<dt>* mnode, dt* mdata);

    /// Removes a node.
    /// Note the Remove() command delete just the Ch_node, not the pointed 'data' object
    void Remove(MotionNode<dt>* mnode);

    /// Removes all nodes.
    void RemoveAll();

    /// Removes a node and deletes its data.
    /// Note the Kill() commands remove and also use delete(data) to free the objects pointed by nodes!,
    void Kill(MotionNode<dt>* mnode);

    /// Kills all nodes.
    void KillAll();

    /// Returns number of elements in list.
    int Count();
};

template <class dt>
MotionList<dt>::MotionList() {
    head = tail = NULL;
}
template <class dt>
MotionList<dt>::~MotionList() {
    RemoveAll();
}

template <class dt>
void MotionList<dt>::AddHead(dt* mdata) {
    MotionNode<dt>* nnode = new MotionNode<dt>;
    nnode->data = mdata;
    nnode->prev = NULL;
    nnode->next = head;
    if (head == NULL)  // first elem
    {
        head = nnode;
        tail = nnode;
    } else {
        head->prev = nnode;
        head = nnode;
    }
}

template <class dt>
void MotionList<dt>::AddTail(dt* mdata) {
    MotionNode<dt>* nnode = new MotionNode<dt>;
    nnode->data = mdata;
    nnode->prev = tail;
    nnode->next = NULL;
    if (head == NULL)  // first elem
    {
        head = nnode;
        tail = nnode;
    } else {
        tail->next = nnode;
        tail = nnode;
    }
}

template <class dt>
bool MotionList<dt>::RemHead() {
    if (head == NULL)
        return false;
    Remove(head);
    return true;
}

template <class dt>
bool MotionList<dt>::RemTail() {
    if (tail == NULL)
        return false;
    Remove(tail);
    return true;
}

template <class dt>
void MotionList<dt>::InsertAfter(MotionNode<dt>* mnode, MotionNode<dt>* newnode) {
    newnode->next = mnode->next;
    newnode->prev = mnode;
    if (mnode->next)
        mnode->next->prev = newnode;
    else
        tail = newnode;
    mnode->next = newnode;
}

template <class dt>
void MotionList<dt>::InsertBefore(MotionNode<dt>* mnode, MotionNode<dt>* newnode) {
    newnode->next = mnode;
    newnode->prev = mnode->prev;
    if (mnode->prev)
        mnode->prev->next = newnode;
    else
        head = newnode;
    mnode->prev = newnode;
}

template <class dt>
void MotionList<dt>::InsertAfter(MotionNode<dt>* mnode, dt* mdata) {
    MotionNode<dt>* nenode = new MotionNode<dt>(mdata);
    InsertAfter(mnode, nenode);
}

template <class dt>
void MotionList<dt>::InsertBefore(MotionNode<dt>* mnode, dt* mdata) {
    MotionNode<dt>* nenode = new MotionNode<dt>(mdata);
    InsertBefore(mnode, nenode);
}

template <class dt>
void MotionList<dt>::Remove(MotionNode<dt>* mnode) {
    if (mnode == head)
        head = mnode->next;
    if (mnode == tail)
        tail = mnode->prev;
    if (mnode->next)
        mnode->next->prev = mnode->prev;
    if (mnode->prev)
        mnode->prev->next = mnode->next;
    delete mnode;
}

template <class dt>
void MotionList<dt>::RemoveAll() {
    for (MotionNode<dt>* mnode = head; mnode != NULL; mnode = head)
        Remove(mnode);
}

template <class dt>
void MotionList<dt>::Kill(MotionNode<dt>* mnode) {
    if (mnode->data)
        delete mnode->data;
    Remove(mnode);
}

template <class dt>
void MotionList<dt>::KillAll() {
    for (MotionNode<dt>* mnode = head; mnode != NULL; mnode = head) {
        if (mnode->data)
            delete mnode->data;
        Remove(mnode);
    }
}

template <class dt>
int MotionList<dt>::Count() {
    int sum = 0;
    for (MotionNode<dt>* mnode = head; mnode != NULL; mnode = mnode->next) {
        sum++;
    }
    return sum;
}

template <class dt>
MotionNode<dt>* MotionList<dt>::GetNum(int num) {
    int sum = 1;
    for (MotionNode<dt>* mnode = head; mnode != NULL; mnode = mnode->next) {
        if (sum == num)
            return mnode;
        sum++;
    }
    return NULL;
}

}  // end namespace motion

#endif
