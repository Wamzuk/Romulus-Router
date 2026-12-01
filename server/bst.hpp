// bst.hpp - a binary search tree (lecture 13: binary search trees).
//
// Same class as the BST from the slides (private Node, m_root, search/insert
// helpers that return the root of the updated subtree, destructor that frees the
// tree). Two differences:
//   * the key is a pair of whole numbers (a longitude and a latitude, each
//     multiplied by 1e7 and rounded), compared longitude first, then latitude
//   * each node also stores the id of the graph node that sits at that point
//
// The graph uses it to answer "have I already created a node at this point?" so
// that road endpoints that meet at an intersection become ONE node.
#pragma once

#include <cstddef>

class CoordBST {
    private:
        struct Node {
            long long lng;   // key, part 1
            long long lat;   // key, part 2
            int id;          // the graph node stored at this point
            Node* left;      // keys that are smaller
            Node* right;     // keys that are larger
            Node(long long g, long long t, int i)
                : lng(g), lat(t), id(i), left(nullptr), right(nullptr) {}
        };

        Node* m_root;        // nullptr when the tree is empty
        size_t m_size;

        Node* insert_helper(Node* p, long long lng, long long lat, int id, int& result);
        static int height_helper(Node* p);
        static void clear_helper(Node* p);

    public:
        CoordBST() : m_root(nullptr), m_size(0) {}
        ~CoordBST() { clear_helper(m_root); }
        CoordBST(const CoordBST&) = delete;            // copying
        CoordBST& operator=(const CoordBST&) = delete;

        // If the point is already in the tree, returns the id stored for it.
        // Otherwise stores `id` for the point and returns `id`.
        int insert(long long lng, long long lat, int id);

        size_t size() const { return m_size; }
        bool empty() const { return m_size == 0; }
        int height() const { return height_helper(m_root); }
};

inline int CoordBST::insert(long long lng, long long lat, int id) {
    int result = id;
    m_root = insert_helper(m_root, lng, lat, id, result);
    return result;
}

inline CoordBST::Node* CoordBST::insert_helper(Node* p, long long lng, long long lat, int id, int& result) {
    if (p == nullptr) {
        ++m_size;                 // only a new node changes the size
        result = id;
        return new Node(lng, lat, id);
    }
    if (lng < p->lng || (lng == p->lng && lat < p->lat))
        p->left = insert_helper(p->left, lng, lat, id, result);
    else if (lng > p->lng || (lng == p->lng && lat > p->lat))
        p->right = insert_helper(p->right, lng, lat, id, result);
    else
        result = p->id;           // key == p's key: already there
    return p;
}

inline int CoordBST::height_helper(Node* p) {
    if (p == nullptr) return -1;  // empty tree
    int hl = height_helper(p->left);
    int hr = height_helper(p->right);
    return 1 + (hl > hr ? hl : hr);
}

inline void CoordBST::clear_helper(Node* p) {
    if (p == nullptr) return;
    clear_helper(p->left);        // free the subtrees first
    clear_helper(p->right);
    delete p;
}