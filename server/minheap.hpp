// minheap.hpp - a binary min-heap (lecture 12: priority queues, binary heaps).
//
// Same class as the MaxHeap from the slides, with the comparison flipped so the
// SMALLEST item is at the root. Dijkstra's algorithm uses it as its priority
// queue: each item is a graph node together with its distance so far.
#pragma once

#include <vector>
#include <cstddef>
#include <stdexcept>
#include <utility>

struct HeapItem {
    double cost; // the key (priority): smaller comes out first
    int node;    // the graph node this cost belongs to
};

class MinHeap {
    private:
        std::vector<HeapItem> m_data; // the tree, level by level

        static size_t parent(size_t i) { return (i - 1) / 2; }
        static size_t left(size_t i) { return 2 * i + 1; }
        static size_t right(size_t i) { return 2 * i + 2; }

        // true if a belongs above b in the heap (equal costs: smaller node first,
        // so the order never changes from run to run)
        static bool before(const HeapItem& a, const HeapItem& b);

        void sift_up(size_t i);
        void sift_down(size_t i);

    public:
        MinHeap() {}

        void push(double cost, int node);
        void pop();
        const HeapItem& top() const;
        size_t size() const { return m_data.size(); }
        bool empty() const { return m_data.empty(); }
};

inline bool MinHeap::before(const HeapItem& a, const HeapItem& b) {
    if (a.cost != b.cost) return a.cost < b.cost;
    return a.node < b.node;
}

inline void MinHeap::push(double cost, int node) {
    HeapItem item;
    item.cost = cost;
    item.node = node;
    m_data.push_back(item);          // still a complete tree
    sift_up(m_data.size() - 1);      // repair one path
}

inline void MinHeap::sift_up(size_t i) {
    while (i > 0 && before(m_data[i], m_data[parent(i)])) {
        std::swap(m_data[i], m_data[parent(i)]);
        i = parent(i);
    }
}

inline void MinHeap::pop() {
    if (empty())
        throw std::underflow_error("pop on empty heap");
    m_data[0] = m_data.back();       // the last element fills the root
    m_data.pop_back();
    if (!empty()) sift_down(0);
}

inline void MinHeap::sift_down(size_t i) {
    size_t n = m_data.size();
    while (true) {
        size_t smallest = i;            // the smallest of i and its children
        if (left(i) < n && before(m_data[left(i)], m_data[smallest])) smallest = left(i);
        if (right(i) < n && before(m_data[right(i)], m_data[smallest])) smallest = right(i);
        if (smallest == i) return;      // i is <= both children: done
        std::swap(m_data[i], m_data[smallest]);
        i = smallest;
    }
}

inline const HeapItem& MinHeap::top() const {
    if (empty())
        throw std::underflow_error("top of empty heap");
    return m_data[0];
}