// places.hpp - nearest-PLACE search (coffee shops, hospitals, bus stops, ...).
//
// Same idea as the road-node snap, but over the named places in the file:
// one k-d tree per category (plus one for "any place"), compared against a
// brute-force scan of the same set. Reuses KdTree and Node from graph.hpp.
#pragma once

#include "graph.hpp"
#include "geo.hpp"

#include <string>
#include <vector>
#include <chrono>
#include <cctype>
#include <cstddef>

class PlaceIndex {
    public:
        struct Place {
            std::string name;
            std::string category;
            double lat = 0;
            double lng = 0;
        };

    private:
        // One group of places: the points, their index in `places`, and a k-d
        // tree over the points. The tree keeps a pointer to `nodes`, so a Group
        // is created once with new and never copied.
        struct Group {
            std::vector<Node> nodes;
            std::vector<int> ids;
            KdTree tree;
        };

        std::vector<std::string> m_names; // m_names[g] is the category of m_groups[g]
        std::vector<Group*> m_groups;
        geo::Projector m_proj;

        int findGroupIndex(const std::string& cat) const;   // -1 if there is none
        const Group* findGroup(const std::string& cat) const;
        void add(const std::string& category, int idx);
        void clearGroups();

        static bool isExcluded(const std::vector<int>& excluded, int id);
        static std::string lower(std::string s);
        static bool sameName(const std::string& placeName, const std::string& startName);

    public:
        std::vector<Place> places;
        double buildMs = 0.0;

        PlaceIndex() {}
        ~PlaceIndex() { clearGroups(); }
        PlaceIndex(const PlaceIndex&) = delete;            // copying
        PlaceIndex& operator=(const PlaceIndex&) = delete;

        // Category "" means any place.
        void build(const std::vector<Place>& p);

        size_t groupSize(const std::string& cat) const;

        // Places to ignore when searching FROM a point that is itself a place:
        // anything within sameSpotM of it, plus anything with the same name within
        // sameNameM (the same building listed twice).
        std::vector<int> excludedAt(double lat, double lng, const std::string& startName,
                                    double sameSpotM, double sameNameM) const;

        // Both return an index into `places`, or -1 if nothing qualifies. Places
        // listed in `excluded` are ignored (so starting AT a place finds the
        // next-nearest one).
        int nearestKd(const std::string& cat, double lat, double lng, const std::vector<int>& excluded) const;
        int nearestBrute(const std::string& cat, double lat, double lng, const std::vector<int>& excluded) const;
};

inline void PlaceIndex::clearGroups() {
    for (size_t i = 0; i < m_groups.size(); ++i)
        delete m_groups[i];
    m_groups.clear();
    m_names.clear();
}

inline int PlaceIndex::findGroupIndex(const std::string& cat) const {
    for (size_t g = 0; g < m_names.size(); ++g) {
        if (m_names[g] == cat) return (int)g;
    }
    return -1;
}

inline const PlaceIndex::Group* PlaceIndex::findGroup(const std::string& cat) const {
    int g = findGroupIndex(cat);
    if (g < 0) return nullptr;
    return m_groups[g];
}

inline void PlaceIndex::add(const std::string& category, int idx) {
    int gi = findGroupIndex(category);
    if (gi < 0) {                        // first place of this category
        m_groups.push_back(new Group());
        m_names.push_back(category);
        gi = (int)m_groups.size() - 1;
    }
    Group* g = m_groups[gi];

    Node n;
    n.lat = places[idx].lat;
    n.lng = places[idx].lng;
    n.px = m_proj.x(n.lng);
    n.py = m_proj.y(n.lat);
    g->nodes.push_back(n);
    g->ids.push_back(idx);
}

inline void PlaceIndex::build(const std::vector<Place>& p) {
    clearGroups();
    places = p;
    double ref = 0;
    for (size_t i = 0; i < places.size(); ++i)
        ref += places[i].lat;
    if (!places.empty()) ref /= (double)places.size();
    m_proj = geo::Projector(ref);

    for (size_t i = 0; i < places.size(); ++i) {
        add("", (int)i);
        if (!places[i].category.empty()) add(places[i].category, (int)i);
    }

    std::chrono::high_resolution_clock::time_point start = std::chrono::high_resolution_clock::now();
    for (size_t g = 0; g < m_groups.size(); ++g)
        m_groups[g]->tree.build(m_groups[g]->nodes);
    std::chrono::high_resolution_clock::time_point end = std::chrono::high_resolution_clock::now();
    std::chrono::duration<double, std::milli> elapsed = end - start;
    buildMs = elapsed.count();
}

inline size_t PlaceIndex::groupSize(const std::string& cat) const {
    const Group* g = findGroup(cat);
    if (g == nullptr) return 0;
    return g->ids.size();
}

inline bool PlaceIndex::isExcluded(const std::vector<int>& excluded, int id) {
    for (size_t i = 0; i < excluded.size(); ++i) {
        if (excluded[i] == id) return true;
    }
    return false;
}

inline std::string PlaceIndex::lower(std::string s) {
    for (size_t i = 0; i < s.size(); ++i)
        s[i] = (char)std::tolower((unsigned char)s[i]);
    return s;
}

// Same name, ignoring case; also accepts a start label like "Tyler Hall, Kingston".
inline bool PlaceIndex::sameName(const std::string& placeName, const std::string& startName) {
    if (placeName.empty() || startName.empty()) return false;
    std::string a = lower(placeName), b = lower(startName);
    return a == b || b.compare(0, a.size() + 1, a + ",") == 0;
}

inline std::vector<int> PlaceIndex::excludedAt(double lat, double lng, const std::string& startName,
                                               double sameSpotM, double sameNameM) const {
    std::vector<int> out;
    for (size_t i = 0; i < places.size(); ++i) {
        double d = geo::haversineMeters(lat, lng, places[i].lat, places[i].lng);
        if (d <= sameSpotM || (d <= sameNameM && sameName(places[i].name, startName)))
            out.push_back((int)i);
    }
    return out;
}

inline int PlaceIndex::nearestKd(const std::string& cat, double lat, double lng,
                                 const std::vector<int>& excluded) const {
    const Group* g = findGroup(cat);
    if (g == nullptr) return -1;
    const std::vector<int>* skip = nullptr;
    if (!excluded.empty()) skip = &excluded;
    int i = g->tree.nearest(m_proj.x(lng), m_proj.y(lat), skip, &g->ids);
    if (i < 0) return -1;
    return g->ids[i];
}

inline int PlaceIndex::nearestBrute(const std::string& cat, double lat, double lng,
                                    const std::vector<int>& excluded) const {
    const Group* g = findGroup(cat);
    if (g == nullptr) return -1;
    double qx = m_proj.x(lng), qy = m_proj.y(lat);
    int best = -1;
    double bestD2 = 1e300;
    for (size_t i = 0; i < g->nodes.size(); ++i) {
        double dx = g->nodes[i].px - qx, dy = g->nodes[i].py - qy;
        double d2 = dx * dx + dy * dy;
        if (d2 < bestD2 && !isExcluded(excluded, g->ids[i])) {
            bestD2 = d2;
            best = g->ids[i];
        }
    }
    return best;
}