// graph.hpp - the road network graph, the k-d tree and brute-force nearest-node
// search, and shortest-path routing with alternatives.
//
// Data structures from CSC 212 used in this file:
//   * std::vector      - nodes, and the adjacency list (a vector of vectors)
//   * KdTree           - a binary search tree that alternates between x and y
//                        (lecture 13). It is built with merge sort (lecture 11)
//                        and searched recursively.
//   * MinHeap          - the binary heap from lecture 12, used by Dijkstra
//   * std::stack       - reverses the path at the end of Dijkstra (lecture 7)
//   * CoordBST         - a BST that merges points that share a coordinate
//   * insertion sort   - orders the final list of routes (lecture 11)
#pragma once

#include "json.hpp"
#include "geo.hpp"
#include "minheap.hpp"
#include "bst.hpp"

#include <vector>
#include <string>
#include <stack>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <stdexcept>
#include <utility>

struct Node {
    double lat;
    double lng;
    // Projected coordinates used by both nearest-search methods (see Projector).
    double px;
    double py;
};

// How the route is travelled. DRIVE uses road speeds and skips footpaths;
// WALK uses walking speed on every walkable edge (roads AND footpaths) and
// ignores one-way restrictions.
enum TravelMode { DRIVE, WALK };

struct Edge {
    int to;          // destination node index
    double length;   // metres
    double time;     // seconds driving (length / road speed)
    double walkTime; // seconds walking (length / walking speed)
    bool driveOk;    // cars may use this edge (false for footpaths, wrong-way one-ways)
    bool walkOk;     // pedestrians may use this edge
};

// Result of a nearest-node query. Both k-d tree and brute force fill this in.
struct NearestResult {
    int nodeId = -1;
    double distMeters = 0.0; // true haversine distance from query point to node
};

// ----------------------------------------------------------------------------
// k-d tree over node projected coordinates (2-D: x, y).
//
// A k-d tree is a BST in which each level compares a different coordinate:
// depth 0 compares x, depth 1 compares y, depth 2 compares x again, and so on.
// Smaller goes left, larger goes right.
//
// To keep the tree short (height about log n), each node holds the MEDIAN of
// the points below it: sort the points on the level's axis with merge sort, put
// the middle one in the node, and build the left and right subtrees from the
// two halves.
// ----------------------------------------------------------------------------
class KdTree {
    private:
        struct KdNode {
            int point;     // index of the graph node stored here
            KdNode* left;  // points on the smaller side of this level's axis
            KdNode* right; // points on the larger side
            KdNode(int p) : point(p), left(nullptr), right(nullptr) {}
        };

        const std::vector<Node>* m_nodes; // the points (owned by whoever built the tree)
        KdNode* m_root;

        double coord(int nodeIndex, int axis) const;

        // build: sort a range of indices by the axis, split at the middle
        KdNode* build_helper(std::vector<int>& idx, size_t lo, size_t hi, int depth);
        void merge_sort(std::vector<int>& A, size_t lo, size_t hi, int axis) const;
        void merge(std::vector<int>& A, size_t lo, size_t mid, size_t hi, int axis) const;

        // search
        void nearest_helper(const KdNode* p, double qx, double qy, int depth, int& best,
                            double& bestD2, const std::vector<int>* excluded,
                            const std::vector<int>* idMap) const;
        static bool is_excluded(const std::vector<int>* excluded, int id);

        static void clear_helper(KdNode* p);

    public:
        KdTree() : m_nodes(nullptr), m_root(nullptr) {}
        ~KdTree() { clear_helper(m_root); }
        KdTree(const KdTree&) = delete;            // copying
        KdTree& operator=(const KdTree&) = delete;

        void build(const std::vector<Node>& nodes);

        // Nearest node to a projected query point (qx, qy). Returns the node
        // index, or -1 if the tree is empty.
        //
        // excluded (optional): a list of ids to ignore, e.g. to find the nearest
        // point OTHER than the one at the query. If idMap is given, a tree point
        // p is looked up as (*idMap)[p] before checking the list.
        int nearest(double qx, double qy, const std::vector<int>* excluded = nullptr,
                    const std::vector<int>* idMap = nullptr) const;
};

inline double KdTree::coord(int nodeIndex, int axis) const {
    const Node& n = (*m_nodes)[nodeIndex];
    if (axis == 0) return n.px;
    return n.py;
}

inline void KdTree::clear_helper(KdNode* p) {
    if (p == nullptr) return;
    clear_helper(p->left);
    clear_helper(p->right);
    delete p;
}

inline void KdTree::build(const std::vector<Node>& nodes) {
    clear_helper(m_root);
    m_root = nullptr;
    m_nodes = &nodes;

    std::vector<int> idx(nodes.size());
    for (size_t i = 0; i < nodes.size(); ++i)
        idx[i] = (int)i;
    m_root = build_helper(idx, 0, idx.size(), 0);   // the range is [lo, hi)
}

inline KdTree::KdNode* KdTree::build_helper(std::vector<int>& idx, size_t lo, size_t hi, int depth) {
    if (hi <= lo)
        return nullptr;                  // empty range: empty tree
    int axis = depth % 2;
    merge_sort(idx, lo, hi - 1, axis);   // sort the range on this level's axis
    size_t mid = lo + (hi - lo) / 2;     // the median goes in this node
    KdNode* p = new KdNode(idx[mid]);
    p->left = build_helper(idx, lo, mid, depth + 1);
    p->right = build_helper(idx, mid + 1, hi, depth + 1);
    return p;
}

// merge sort, as in lecture 11 (lo and hi are both included), except that two
// indices are compared by their coordinate on the given axis
inline void KdTree::merge_sort(std::vector<int>& A, size_t lo, size_t hi, int axis) const {
    if (hi <= lo) return;
    size_t mid = lo + ((hi - lo) / 2);
    merge_sort(A, lo, mid, axis);
    merge_sort(A, mid + 1, hi, axis);
    merge(A, lo, mid, hi, axis);
}

inline void KdTree::merge(std::vector<int>& A, size_t lo, size_t mid, size_t hi, int axis) const {
    std::vector<int> B(hi - lo + 1);
    size_t i = lo, j = mid + 1, k = 0;
    while (i <= mid && j <= hi) {
        if (coord(A[i], axis) <= coord(A[j], axis)) {
            B[k++] = A[i++];
        } else {
            B[k++] = A[j++];
        }
    }
    while (i <= mid) B[k++] = A[i++];
    while (j <= hi) B[k++] = A[j++];
    for (k = 0; k < B.size(); ++k) {
        A[lo + k] = B[k];
    }
}

inline bool KdTree::is_excluded(const std::vector<int>* excluded, int id) {
    if (excluded == nullptr) return false;
    for (size_t i = 0; i < excluded->size(); ++i) {
        if ((*excluded)[i] == id) return true;
    }
    return false;
}

inline int KdTree::nearest(double qx, double qy, const std::vector<int>* excluded,
                           const std::vector<int>* idMap) const {
    if (m_root == nullptr) return -1;
    int best = -1;
    double bestD2 = 1e300;   // squared distance of the best point found so far
    nearest_helper(m_root, qx, qy, 0, best, bestD2, excluded, idMap);
    return best;
}

inline void KdTree::nearest_helper(const KdNode* p, double qx, double qy, int depth, int& best,
                                   double& bestD2, const std::vector<int>* excluded,
                                   const std::vector<int>* idMap) const {
    if (p == nullptr) return;

    // is the point stored here the best one so far?
    double dx = (*m_nodes)[p->point].px - qx;
    double dy = (*m_nodes)[p->point].py - qy;
    double d2 = dx * dx + dy * dy;
    int id = p->point;
    if (idMap != nullptr) id = (*idMap)[p->point];
    if (d2 < bestD2 && !is_excluded(excluded, id)) {
        bestD2 = d2;
        best = p->point;
    }

    // go first to the side of the splitting line that the query is on
    int axis = depth % 2;
    double diff;
    if (axis == 0) diff = qx - (*m_nodes)[p->point].px;
    else diff = qy - (*m_nodes)[p->point].py;

    const KdNode* nearSide = p->right;
    const KdNode* farSide = p->left;
    if (diff < 0) {
        nearSide = p->left;
        farSide = p->right;
    }

    nearest_helper(nearSide, qx, qy, depth + 1, best, bestD2, excluded, idMap);
    // Only cross to the far side if the splitting line is closer than the best
    // distance found so far: this pruning is what makes the search fast.
    if (diff * diff < bestD2)
        nearest_helper(farSide, qx, qy, depth + 1, best, bestD2, excluded, idMap);
}

// ----------------------------------------------------------------------------
// The road network.
// ----------------------------------------------------------------------------
class Graph {
    public:
        // The result of a shortest-path search.
        struct PathResult {
            std::vector<int> nodes;     // node indices from start to end
            double distanceMeters = 0.0;
            double travelSeconds = 0.0;
            bool found = false;
        };

    private:
        std::vector<Node> m_nodes;
        std::vector<std::vector<Edge> > m_adj;      // adjacency list, parallel to m_nodes
        std::vector<std::vector<int> > m_edgeId;    // m_edgeId[u][i] = global id of edge i of u
        size_t m_totalEdges;
        KdTree m_kdtree;
        geo::Projector m_projector;
        double m_kdTreeBuildMs;
        bool m_speedInfoFound;                      // true if any road carried a maxspeed
        int m_walkOnlyLines;                        // footpath-type lines seen during build()
        std::vector<std::string> m_warnings;

        // build helpers
        double pickReferenceLat(const std::vector<const json::Value*>& feats) const;
        static bool firstLat(const json::Value& coords, double& outLat);
        int getOrCreateNode(double lng, double lat, CoordBST& nodeOf);
        void addLineString(const json::Value* geom, const json::Value* props, CoordBST& nodeOf);
        void addLineFromCoords(const json::Value& coords, const json::Value* props, CoordBST& nodeOf);
        void addEdge(int from, int to, double length, double time,
                     double walkTime, bool driveOk, bool walkOk);

        // routing helpers
        static double overlapFraction(const PathResult& a, const PathResult& b);
        void penaliseEdges(const PathResult& p, std::vector<double>& penalty, double factor) const;
        NearestResult makeResult(int id, double lat, double lng) const;

    public:
        Graph() : m_totalEdges(0), m_kdTreeBuildMs(0.0), m_speedInfoFound(false), m_walkOnlyLines(0) {}
        Graph(const Graph&) = delete;            // copying
        Graph& operator=(const Graph&) = delete;

        size_t nodeCount() const { return m_nodes.size(); }
        size_t edgeCount() const;
        const Node& node(int i) const { return m_nodes[i]; }
        double kdTreeBuildMs() const { return m_kdTreeBuildMs; }
        bool speedInfoFound() const { return m_speedInfoFound; }
        const std::vector<std::string>& warnings() const { return m_warnings; }

        // Build the graph from parsed GeoJSON. Throws std::runtime_error on bad input.
        void build(const json::Value& geojson);

        // nearest-node search, two ways (they must always agree)
        NearestResult nearestKd(double lat, double lng) const;
        NearestResult nearestBrute(double lat, double lng) const;

        // Dijkstra's algorithm with a binary min-heap. Shortest path by travel
        // time (seconds); the path is empty (found == false) if unreachable.
        // edgePenalty (optional): a multiplier per edge, used to push a search
        // away from routes that were already found (alternative routes).
        PathResult dijkstra(int src, int dst, TravelMode mode = WALK,
                            const std::vector<double>* edgePenalty = nullptr) const;

        // Up to k routes: the best one, plus alternatives found by penalising the
        // edges of routes already returned. Sorted so the fastest is first.
        std::vector<PathResult> routes(int src, int dst, int k, TravelMode mode = WALK) const;
};

// ---------------------------------------------------------------------------
// Building the graph
// ---------------------------------------------------------------------------

inline size_t Graph::edgeCount() const {
    size_t e = 0;
    for (size_t i = 0; i < m_adj.size(); ++i)
        e += m_adj[i].size();
    return e;
}

inline void Graph::build(const json::Value& geojson) {
    m_nodes.clear();
    m_adj.clear();
    m_edgeId.clear();
    m_totalEdges = 0;
    m_warnings.clear();
    m_speedInfoFound = false;
    m_walkOnlyLines = 0;

    const json::Value* feats = geojson.find("features");
    std::vector<const json::Value*> featureList;
    if (geojson.asString() == "" && geojson.find("type")) {
        std::string t = geojson.find("type")->asString();
        if (t == "FeatureCollection") {
            if (!feats || !feats->isArray()) throw std::runtime_error("FeatureCollection has no features array.");
            for (size_t i = 0; i < feats->arr->size(); ++i)
                featureList.push_back(&(*feats->arr)[i]);
        } else if (t == "Feature") {
            featureList.push_back(&geojson);
        } else {
            // A bare geometry.
            featureList.push_back(&geojson);
        }
    } else {
        throw std::runtime_error("Input is not valid GeoJSON (missing \"type\").");
    }

    // Compute a reference latitude for the projection from the first coords.
    double refLat = pickReferenceLat(featureList);
    m_projector = geo::Projector(refLat);

    // Points are rounded to ~1e-7 degrees (about 1 cm) so endpoints that are
    // meant to be the same intersection merge into one node. This BST answers
    // "have we already made a node at this point?".
    CoordBST nodeOf;

    int lineCount = 0, polyIgnored = 0, pointIgnored = 0;

    for (size_t fi = 0; fi < featureList.size(); ++fi) {
        const json::Value* f = featureList[fi];
        const json::Value* geom = nullptr;
        const json::Value* props = nullptr;
        if (f->find("type") && f->find("type")->asString() == "Feature") {
            geom = f->find("geometry");
            props = f->find("properties");
        } else {
            geom = f; // bare geometry
        }
        if (!geom || geom->isNull()) continue;
        std::string gtype = geom->find("type") ? geom->find("type")->asString() : "";

        if (gtype == "LineString") {
            addLineString(geom, props, nodeOf);
            lineCount++;
        } else if (gtype == "MultiLineString") {
            const json::Value* coords = geom->find("coordinates");
            if (coords && coords->isArray()) {
                for (size_t pi = 0; pi < coords->arr->size(); ++pi) {
                    addLineFromCoords((*coords->arr)[pi], props, nodeOf);
                    lineCount++;
                }
            }
        } else if (gtype == "Polygon" || gtype == "MultiPolygon") {
            polyIgnored++;
        } else if (gtype == "Point" || gtype == "MultiPoint") {
            pointIgnored++;
        }
    }

    if (m_nodes.empty() || lineCount == 0) {
        throw std::runtime_error("No road lines (LineString features) found in the file.");
    }

    if (!m_speedInfoFound) {
        m_warnings.push_back("No maxspeed tags found; travel times use per-class default speeds.");
    }
    if (m_walkOnlyLines > 0) {
        m_warnings.push_back("Loaded " + std::to_string(m_walkOnlyLines) +
                             " footpath line(s); they are used in walking mode only.");
    }
    if (polyIgnored > 0) {
        m_warnings.push_back("Ignored " + std::to_string(polyIgnored) +
                             " polygon feature" + (polyIgnored == 1 ? "" : "s") + " (boundary).");
    }

    // Build the k-d tree and time it (the one-off cost the proposal measures).
    std::chrono::high_resolution_clock::time_point start = std::chrono::high_resolution_clock::now();
    m_kdtree.build(m_nodes);
    std::chrono::high_resolution_clock::time_point end = std::chrono::high_resolution_clock::now();
    std::chrono::duration<double, std::milli> elapsed = end - start;
    m_kdTreeBuildMs = elapsed.count();
}

inline double Graph::pickReferenceLat(const std::vector<const json::Value*>& feats) const {
    for (size_t i = 0; i < feats.size(); ++i) {
        const json::Value* f = feats[i];
        const json::Value* geom = (f->find("type") && f->find("type")->asString() == "Feature")
                                      ? f->find("geometry") : f;
        if (!geom || geom->isNull()) continue;
        const json::Value* coords = geom->find("coordinates");
        if (!coords) continue;
        double lat;
        if (firstLat(*coords, lat)) return lat;
    }
    return 0.0;
}

inline bool Graph::firstLat(const json::Value& coords, double& outLat) {
    if (coords.isArray() && coords.arr && !coords.arr->empty()) {
        const json::Value& first = (*coords.arr)[0];
        if (first.isNumber()) {
            // This array is [lng, lat].
            if (coords.arr->size() >= 2) { outLat = (*coords.arr)[1].asNumber(); return true; }
            return false;
        }
        return firstLat(first, outLat);
    }
    return false;
}

inline int Graph::getOrCreateNode(double lng, double lat, CoordBST& nodeOf) {
    long long qlng = llround(lng * 1e7);
    long long qlat = llround(lat * 1e7);
    int next = (int)m_nodes.size();
    int id = nodeOf.insert(qlng, qlat, next);   // existing id, or `next` if new
    if (id != next) return id;                  // the point already has a node

    Node n;
    n.lat = lat;
    n.lng = lng;
    n.px = m_projector.x(lng);
    n.py = m_projector.y(lat);
    m_nodes.push_back(n);
    m_adj.push_back(std::vector<Edge>());
    m_edgeId.push_back(std::vector<int>());
    return id;
}

inline void Graph::addLineString(const json::Value* geom, const json::Value* props, CoordBST& nodeOf) {
    const json::Value* coords = geom->find("coordinates");
    if (!coords || !coords->isArray()) return;
    addLineFromCoords(*coords, props, nodeOf);
}

inline void Graph::addLineFromCoords(const json::Value& coords, const json::Value* props, CoordBST& nodeOf) {
    if (!coords.isArray() || !coords.arr || coords.arr->size() < 2) return;

    // Figure out the edge weights for this road.
    std::string roadClass;
    if (props) {
        const json::Value* cls = props->find("class");
        if (!cls) cls = props->find("highway");
        if (cls) roadClass = cls->asString();
    }
    bool oneway = false;
    double speedMps = 0.0;
    if (props) {
        const json::Value* ow = props->find("oneway");
        if (ow && ow->asString() == "yes") oneway = true;
        const json::Value* ms = props->find("maxspeed");
        if (ms) {
            std::string sval = ms->isString() ? ms->asString()
                                              : (ms->isNumber() ? std::to_string((long)ms->asNumber()) : "");
            speedMps = geo::parseSpeedMps(sval);
            if (speedMps > 0) m_speedInfoFound = true;
        }
    }
    if (speedMps <= 0) speedMps = geo::defaultSpeedMps(roadClass);

    // Walking: footpaths are walk-only; roads are walkable at walking speed.
    bool walkOnly = geo::isWalkOnlyClass(roadClass);
    bool walkable = geo::isWalkableClass(roadClass);
    double walkMps = geo::walkSpeedMps(roadClass);
    if (walkOnly) m_walkOnlyLines++;

    // Walk the vertices, connecting consecutive points with edges.
    int prevId = -1;
    double prevLng = 0, prevLat = 0;
    for (size_t pi = 0; pi < coords.arr->size(); ++pi) {
        const json::Value& pt = (*coords.arr)[pi];
        if (!pt.isArray() || !pt.arr || pt.arr->size() < 2) continue;
        double lng = (*pt.arr)[0].asNumber();
        double lat = (*pt.arr)[1].asNumber();
        int id = getOrCreateNode(lng, lat, nodeOf);
        if (prevId != -1 && id != prevId) {
            double len = geo::haversineMeters(prevLat, prevLng, lat, lng);
            double t = len / speedMps;
            double wt = len / walkMps;
            // One-way applies to cars only; pedestrians may walk either way.
            addEdge(prevId, id, len, t, wt, !walkOnly, walkable);
            addEdge(id, prevId, len, t, wt, !walkOnly && !oneway, walkable);
        }
        prevId = id;
        prevLng = lng;
        prevLat = lat;
    }
}

inline void Graph::addEdge(int from, int to, double length, double time,
                           double walkTime, bool driveOk, bool walkOk) {
    Edge e;
    e.to = to;
    e.length = length;
    e.time = time;
    e.walkTime = walkTime;
    e.driveOk = driveOk;
    e.walkOk = walkOk;
    m_adj[from].push_back(e);
    m_edgeId[from].push_back((int)m_totalEdges);
    m_totalEdges++;
}

// ---------------------------------------------------------------------------
// Nearest node: k-d tree vs brute force
// ---------------------------------------------------------------------------

inline NearestResult Graph::makeResult(int id, double lat, double lng) const {
    NearestResult r;
    r.nodeId = id;
    if (id >= 0) {
        r.distMeters = geo::haversineMeters(lat, lng, m_nodes[id].lat, m_nodes[id].lng);
    }
    return r;
}

inline NearestResult Graph::nearestKd(double lat, double lng) const {
    double qx = m_projector.x(lng), qy = m_projector.y(lat);
    int id = m_kdtree.nearest(qx, qy);
    return makeResult(id, lat, lng);
}

// Brute force: look at every node and keep the closest. O(n).
inline NearestResult Graph::nearestBrute(double lat, double lng) const {
    double qx = m_projector.x(lng), qy = m_projector.y(lat);
    int best = -1;
    double bestD2 = 1e300;
    for (size_t i = 0; i < m_nodes.size(); ++i) {
        double dx = m_nodes[i].px - qx;
        double dy = m_nodes[i].py - qy;
        double d2 = dx * dx + dy * dy;
        if (d2 < bestD2) { bestD2 = d2; best = (int)i; }
    }
    return makeResult(best, lat, lng);
}

// ---------------------------------------------------------------------------
// Routing
// ---------------------------------------------------------------------------

inline Graph::PathResult Graph::dijkstra(int src, int dst, TravelMode mode,
                                         const std::vector<double>* edgePenalty) const {
    bool walk = (mode == WALK);
    PathResult out;
    if (src < 0 || dst < 0 || src >= (int)m_nodes.size() || dst >= (int)m_nodes.size())
        return out;

    const double INF = 1e18;
    std::vector<double> dist(m_nodes.size(), INF);
    std::vector<int> prev(m_nodes.size(), -1);
    std::vector<int> prevEdge(m_nodes.size(), -1);

    MinHeap pq;
    dist[src] = 0.0;
    pq.push(0.0, src);

    while (!pq.empty()) {
        double d = pq.top().cost;
        int u = pq.top().node;
        pq.pop();
        if (d > dist[u]) continue;     // an older, longer entry for u: skip it
        if (u == dst) break;
        const std::vector<Edge>& edges = m_adj[u];
        for (size_t ei = 0; ei < edges.size(); ++ei) {
            const Edge& e = edges[ei];
            if (walk ? !e.walkOk : !e.driveOk) continue;
            double w = walk ? e.walkTime : e.time;
            if (edgePenalty != nullptr) w *= (*edgePenalty)[m_edgeId[u][ei]];
            double nd = d + w;
            if (nd < dist[e.to]) {
                dist[e.to] = nd;
                prev[e.to] = u;
                prevEdge[e.to] = (int)ei;
                pq.push(nd, e.to);
            }
        }
    }

    if (dist[dst] >= INF) return out;  // unreachable

    // Follow prev[] back from dst to src. That gives the path backwards, so push
    // it on a stack and pop it into a vector to get start -> end order.
    std::stack<int> backwards;
    for (int v = dst; v != -1; v = prev[v])
        backwards.push(v);
    while (!backwards.empty()) {
        out.nodes.push_back(backwards.top());
        backwards.pop();
    }
    out.found = true;

    // Sum the REAL (unpenalised) length and time along the path.
    for (int v = dst; prev[v] != -1; v = prev[v]) {
        const Edge& e = m_adj[prev[v]][prevEdge[v]];
        out.distanceMeters += e.length;
        out.travelSeconds += walk ? e.walkTime : e.time;
    }
    return out;
}

// Fraction of b's directed edges that also appear in a.
inline double Graph::overlapFraction(const PathResult& a, const PathResult& b) {
    if (b.nodes.size() < 2) return 0.0;
    int shared = 0, total = 0;
    for (size_t i = 0; i + 1 < b.nodes.size(); ++i) {
        total++;
        for (size_t j = 0; j + 1 < a.nodes.size(); ++j) {
            if (a.nodes[j] == b.nodes[i] && a.nodes[j + 1] == b.nodes[i + 1]) {
                shared++;
                break;
            }
        }
    }
    return total ? (double)shared / total : 0.0;
}

inline void Graph::penaliseEdges(const PathResult& p, std::vector<double>& penalty, double factor) const {
    for (size_t i = 0; i + 1 < p.nodes.size(); ++i) {
        int u = p.nodes[i], v = p.nodes[i + 1];
        const std::vector<Edge>& edges = m_adj[u];
        for (size_t ei = 0; ei < edges.size(); ++ei) {
            if (edges[ei].to == v) penalty[m_edgeId[u][ei]] *= factor;
        }
    }
}

inline std::vector<Graph::PathResult> Graph::routes(int src, int dst, int k, TravelMode mode) const {
    std::vector<PathResult> results;
    if (k < 1) k = 1;

    // Per-edge multiplier, 1.0 = no penalty.
    std::vector<double> penalty(m_totalEdges, 1.0);

    for (int attempt = 0; attempt < k * 4 && (int)results.size() < k; ++attempt) {
        PathResult p = dijkstra(src, dst, mode, results.empty() ? nullptr : &penalty);
        if (!p.found) break;

        // Skip it if its node sequence is identical to a route we already have.
        bool duplicate = false;
        for (size_t i = 0; i < results.size(); ++i) {
            if (results[i].nodes == p.nodes) { duplicate = true; break; }
        }
        if (!duplicate) {
            // Reject near-identical alternatives (>80% shared edges with the
            // best route) so the list offers genuinely different options.
            if (results.empty() || overlapFraction(results[0], p) < 0.8) {
                results.push_back(p);
            }
        }

        if ((int)results.size() >= k) break;

        // Penalise the edges of the route we just accepted (or the best route
        // on the first alternative pass) to push the next search away from it.
        const PathResult& toPenalise = duplicate ? results.back() : p;
        penaliseEdges(toPenalise, penalty, 1.6);
    }

    // Insertion sort by travel time (lecture 11), so rank 1 is the fastest.
    for (size_t i = 1; i < results.size(); ++i) {
        for (size_t j = i; j > 0; --j) {
            if (results[j].travelSeconds < results[j - 1].travelSeconds) {
                std::swap(results[j], results[j - 1]);
            } else {
                break;
            }
        }
    }
    return results;
}