// main.cpp - Romulus Router C++ server.
//
// Serves the Map Viewer web page and implements the four endpoints the page
// calls:
//   GET  /                -> the Map Viewer HTML page
//   POST /api/graph       -> build the road network from uploaded GeoJSON text
//   POST /api/route       -> snap start/end to nodes and find routes
//   POST /api/benchmark   -> compare k-d tree vs brute force over many queries
//   POST /api/places      -> load the named places for nearest-place search
//   POST /api/nearest     -> nearest place to a point, k-d tree vs brute force
//
// The web page does all the drawing; every graph, k-d tree, snapping, routing
// and timing calculation happens here so the comparison is measured in C++.

#include "http.hpp"
#include "json.hpp"
#include "geo.hpp"
#include "graph.hpp"
#include "places.hpp"

#include <fstream>
#include <sstream>
#include <mutex>
#include <memory>
#include <map>
#include <ctime>
#include <thread>
#include <random>
#ifndef _WIN32
#include <sys/wait.h>
#include <unistd.h>
#endif
#include <chrono>
#include <iostream>
#include <string>
#include <cstdlib>
#include <cctype>
#include <algorithm>
#include <vector>

typedef std::chrono::high_resolution_clock Clock;

// Microseconds elapsed since `start` (timing code as in lecture 2).
static double microsSince(Clock::time_point start) {
    Clock::time_point end = Clock::now();
    std::chrono::duration<double, std::micro> elapsed = end - start;
    return elapsed.count();
}

// --------------------------------------------------------------------------
// The loaded graph and places. The server handles each connection on its own
// thread, so every handler locks the visitor's own session mutex for as long as it
// uses these pointers. A new /api/graph (or /api/places) upload deletes that
// visitor's old object and stores the new one.
// --------------------------------------------------------------------------
//
// PER-VISITOR SESSIONS: the page sends a random id in the X-Session-Id header.
// Each id gets its own Session (its own graph and places), so one visitor
// loading a map never changes what another visitor sees or routes on.
// --------------------------------------------------------------------------
struct Session {
    std::mutex mu;                  // guards graph and places of THIS visitor only
    Graph* graph = nullptr;
    PlaceIndex* places = nullptr;
    time_t lastUsed = 0;
    ~Session() { delete graph; delete places; }
};

static std::mutex g_sessionsMu;     // guards the g_sessions map itself
static std::map<std::string, std::shared_ptr<Session> > g_sessions;
static const time_t SESSION_IDLE_SECONDS = 30 * 60;   // drop a visitor's maps after 30 idle minutes
static const size_t MAX_SESSIONS = 50;                // each one holds a whole road network in memory
static std::string g_htmlPath;

// Find (or create) the session for this request. Returns nullptr if the server is full.
static std::shared_ptr<Session> getSession(const http::Request& req) {
    std::string id;
    std::map<std::string, std::string>::const_iterator it = req.headers.find("x-session-id");
    if (it != req.headers.end()) id = it->second;
    if (id.empty() || id.size() > 64) id = "anonymous";

    std::lock_guard<std::mutex> lock(g_sessionsMu);
    time_t now = time(nullptr);
    // Forget idle visitors. A handler that is still using one keeps it alive (shared_ptr).
    for (std::map<std::string, std::shared_ptr<Session> >::iterator i = g_sessions.begin(); i != g_sessions.end();) {
        if (i->first != id && now - i->second->lastUsed > SESSION_IDLE_SECONDS) i = g_sessions.erase(i);
        else ++i;
    }
    std::shared_ptr<Session>& s = g_sessions[id];
    if (!s) {
        if (g_sessions.size() > MAX_SESSIONS) { g_sessions.erase(id); return nullptr; }
        s = std::make_shared<Session>();
    }
    s->lastUsed = now;
    return s;
}

static http::Response jsonResponse(const json::Value& v, int status = 200) {
    http::Response r;
    r.status = status;
    r.contentType = "application/json";
    r.body = json::dump(v);
    return r;
}

static http::Response errorResponse(const std::string& msg, int status = 400) {
    json::Value v = json::Value::makeObject();
    v.set("error", msg);
    return jsonResponse(v, status);
}

// Build the JSON object for a snapped point: {nodeId, lat, lng, offsetMeters}.
static json::Value snapJson(const Graph& g, const NearestResult& nr) {
    json::Value v = json::Value::makeObject();
    v.set("nodeId", (double)nr.nodeId);
    v.set("lat", g.node(nr.nodeId).lat);
    v.set("lng", g.node(nr.nodeId).lng);
    v.set("offsetMeters", nr.distMeters);
    return v;
}

// Convert a path (node indices) into a GeoJSON LineString geometry object.
static json::Value pathGeometry(const Graph& g, const std::vector<int>& path) {
    json::Value geom = json::Value::makeObject();
    geom.set("type", "LineString");
    json::Value coords = json::Value::makeArray();
    for (size_t i = 0; i < path.size(); i++) {
        int id = path[i];
        json::Value pair = json::Value::makeArray();
        pair.push_back(g.node(id).lng); // GeoJSON is [lng, lat]
        pair.push_back(g.node(id).lat);
        coords.push_back(pair);
    }
    geom.set("coordinates", coords);
    return geom;
}

// Run one full routing query with the chosen nearest-node method and build the
// "run" object the front-end expects.
//
// useKd:  true = snap with the k-d tree, false = snap with brute force.
// repeat: how many times to repeat the lookup/search so timings are stable.
static json::Value runRouting(const Graph& g,
                              double startLat, double startLng,
                              double endLat, double endLng,
                              int alternatives, int repeat,
                              bool useKd, TravelMode mode) {
    json::Value run = json::Value::makeObject();

    // --- Nearest-node lookup, timed and repeated ---
    NearestResult snapStart, snapEnd;
    if (repeat < 1) repeat = 1;

    Clock::time_point t0 = Clock::now();
    for (int i = 0; i < repeat; i++) {
        if (useKd) {
            snapStart = g.nearestKd(startLat, startLng);
            snapEnd = g.nearestKd(endLat, endLng);
        } else {
            snapStart = g.nearestBrute(startLat, startLng);
            snapEnd = g.nearestBrute(endLat, endLng);
        }
    }
    double lookupTotalMicros = microsSince(t0);
    // Average per single lookup call (two lookups per repeat).
    double lookupMicrosAvg = lookupTotalMicros / (repeat * 2.0);

    if (snapStart.nodeId < 0 || snapEnd.nodeId < 0) {
        run.set("error", "Could not snap the points to the road network.");
        return run;
    }

    // --- Shared route search with alternatives, timed ---
    Clock::time_point t1 = Clock::now();
    std::vector<Graph::PathResult> paths = g.routes(snapStart.nodeId, snapEnd.nodeId, alternatives, mode);
    double searchMicros = microsSince(t1);

    if (paths.empty()) {
        run.set("error", "No route exists between these points on the loaded network.");
        return run;
    }

    run.set("snappedStart", snapJson(g, snapStart));
    run.set("snappedEnd", snapJson(g, snapEnd));

    json::Value routes = json::Value::makeArray();
    int rank = 1;
    for (size_t i = 0; i < paths.size(); i++) {
        const Graph::PathResult& p = paths[i];
        json::Value rt = json::Value::makeObject();
        rt.set("rank", (double)rank++);
        rt.set("geometry", pathGeometry(g, p.nodes));
        rt.set("distanceMeters", p.distanceMeters);
        rt.set("travelSeconds", p.travelSeconds);
        routes.push_back(rt);
    }
    run.set("routes", routes);

    run.set("lookupMicrosAvg", lookupMicrosAvg);
    run.set("searchMicros", searchMicros);
    run.set("totalMicros", lookupMicrosAvg + searchMicros);
    return run;
}

// --------------------------------------------------------------------------
// Endpoint handlers
// --------------------------------------------------------------------------

static http::Response handleGraph(const http::Request& req) {
    json::Value parsed;
    try {
        parsed = json::parse(req.body);
    } catch (const std::exception& e) {
        return errorResponse(std::string("The file is not valid JSON: ") + e.what());
    }

    // Build the new graph first (this is the slow part), without holding the lock.
    Graph* graph = new Graph();
    try {
        graph->build(parsed);
    } catch (const std::exception& e) {
        delete graph;
        return errorResponse(e.what());
    }

    json::Value out = json::Value::makeObject();
    out.set("nodes", (double)graph->nodeCount());
    out.set("edges", (double)graph->edgeCount());
    out.set("kdTreeBuildMs", graph->kdTreeBuildMs());
    out.set("speedInfoFound", graph->speedInfoFound());
    json::Value warnings = json::Value::makeArray();
    for (size_t i = 0; i < graph->warnings().size(); i++) warnings.push_back(graph->warnings()[i]);
    out.set("warnings", warnings);

    // Swap it in: delete the old graph and keep the new one.
    std::shared_ptr<Session> sess = getSession(req);
    if (!sess) { delete graph; return errorResponse("Server is busy with too many visitors. Try again in a few minutes.", 503); }
    {
        std::lock_guard<std::mutex> lock(sess->mu);
        delete sess->graph;
        sess->graph = graph;
    }
    return jsonResponse(out);
}

static http::Response handleRoute(const http::Request& req) {
    std::shared_ptr<Session> sess = getSession(req);
    if (!sess) return errorResponse("Server is busy with too many visitors. Try again in a few minutes.", 503);
    std::lock_guard<std::mutex> lock(sess->mu);
    Graph* graph = sess->graph;
    if (!graph) return errorResponse("No road network loaded yet. Upload a GeoJSON file first.");

    json::Value body;
    try {
        body = json::parse(req.body);
    } catch (const std::exception& e) {
        return errorResponse(std::string("Bad request body: ") + e.what());
    }

    const json::Value* start = body.find("start");
    const json::Value* end = body.find("end");
    if (!start || !end || !start->find("lat") || !end->find("lat"))
        return errorResponse("Request must include start and end points with lat/lng.");

    double sLat = start->find("lat")->asNumber();
    double sLng = start->find("lng")->asNumber();
    double eLat = end->find("lat")->asNumber();
    double eLng = end->find("lng")->asNumber();

    std::string method = body.find("method") ? body.find("method")->asString("kdtree") : "kdtree";
    int alternatives = body.find("alternatives") ? (int)body.find("alternatives")->asNumber(3) : 3;
    int repeat = body.find("repeat") ? (int)body.find("repeat")->asNumber(1000) : 1000;
    if (alternatives < 1) alternatives = 1;
    if (alternatives > 10) alternatives = 10;

    // "mode": "walk" (default; uses footpaths + roads) or "drive" (roads only).
    std::string modeStr = body.find("mode") ? body.find("mode")->asString("walk") : "walk";
    TravelMode travel = (modeStr == "drive") ? DRIVE : WALK;

    json::Value out = json::Value::makeObject();
    out.set("speedInfoFound", graph->speedInfoFound());

    if (method == "brute") {
        out.set("brute", runRouting(*graph, sLat, sLng, eLat, eLng, alternatives, repeat, false, travel));
    } else if (method == "both") {
        json::Value kd = runRouting(*graph, sLat, sLng, eLat, eLng, alternatives, repeat, true, travel);
        json::Value brute = runRouting(*graph, sLat, sLng, eLat, eLng, alternatives, repeat, false, travel);
        out.set("kdtree", kd);
        out.set("brute", brute);

        // Lookup speedup = brute lookup time / k-d tree lookup time.
        const json::Value* kdLook = kd.find("lookupMicrosAvg");
        const json::Value* brLook = brute.find("lookupMicrosAvg");
        double speedup = 0.0;
        if (kdLook && brLook && kdLook->asNumber() > 0)
            speedup = brLook->asNumber() / kdLook->asNumber();
        out.set("lookupSpeedup", speedup);

        // sameResult: did both snap to the same nodes and find the same best route?
        bool same = true;
        const json::Value* ks = kd.find("snappedStart");
        const json::Value* bs = brute.find("snappedStart");
        const json::Value* ke = kd.find("snappedEnd");
        const json::Value* be = brute.find("snappedEnd");
        if (ks && bs && ke && be) {
            if (ks->find("nodeId")->asNumber() != bs->find("nodeId")->asNumber()) same = false;
            if (ke->find("nodeId")->asNumber() != be->find("nodeId")->asNumber()) same = false;
        } else {
            same = false;
        }
        out.set("sameResult", same);
    } else {
        out.set("kdtree", runRouting(*graph, sLat, sLng, eLat, eLng, alternatives, repeat, true, travel));
    }

    return jsonResponse(out);
}

static http::Response handleBenchmark(const http::Request& req) {
    std::shared_ptr<Session> sess = getSession(req);
    if (!sess) return errorResponse("Server is busy with too many visitors. Try again in a few minutes.", 503);
    std::lock_guard<std::mutex> lock(sess->mu);
    Graph* graph = sess->graph;
    if (!graph) return errorResponse("No road network loaded yet. Upload a GeoJSON file first.");
    if (graph->nodeCount() == 0) return errorResponse("The loaded network has no nodes.");

    json::Value body;
    try {
        body = req.body.empty() ? json::Value::makeObject() : json::parse(req.body);
    } catch (...) {
        body = json::Value::makeObject();
    }
    int queries = body.find("queries") ? (int)body.find("queries")->asNumber(10000) : 10000;
    unsigned seed = body.find("seed") ? (unsigned)body.find("seed")->asNumber(1) : 1u;
    if (queries < 1) queries = 1;
    if (queries > 2000000) queries = 2000000;

    // Build the set of random query points inside the data's bounding box.
    double minLat = 1e18, maxLat = -1e18, minLng = 1e18, maxLng = -1e18;
    for (size_t i = 0; i < graph->nodeCount(); i++) {
        const Node& n = graph->node((int)i);
        if (n.lat < minLat) minLat = n.lat;
        if (n.lat > maxLat) maxLat = n.lat;
        if (n.lng < minLng) minLng = n.lng;
        if (n.lng > maxLng) maxLng = n.lng;
    }

    // Same seed -> same random points every time (as in lecture 2: srand/rand).
    std::srand(seed);
    std::vector<double> qLat(queries), qLng(queries);
    for (int i = 0; i < queries; i++) {
        qLat[i] = minLat + (maxLat - minLat) * ((double)std::rand() / RAND_MAX);
        qLng[i] = minLng + (maxLng - minLng) * ((double)std::rand() / RAND_MAX);
    }

    // --- k-d tree pass ---
    std::vector<int> kdResult(queries);
    Clock::time_point t0 = Clock::now();
    for (int i = 0; i < queries; i++) {
        kdResult[i] = graph->nearestKd(qLat[i], qLng[i]).nodeId;
    }
    double kdTotalMs = microsSince(t0) / 1000.0;

    // --- brute-force pass ---
    std::vector<int> bruteResult(queries);
    Clock::time_point t1 = Clock::now();
    for (int i = 0; i < queries; i++) {
        bruteResult[i] = graph->nearestBrute(qLat[i], qLng[i]).nodeId;
    }
    double bruteTotalMs = microsSince(t1) / 1000.0;

    // The two methods must agree on every query.
    int mismatches = 0;
    for (int i = 0; i < queries; i++) if (kdResult[i] != bruteResult[i]) mismatches++;

    double kdAvgMicros = (kdTotalMs * 1000.0) / queries;
    double bruteAvgMicros = (bruteTotalMs * 1000.0) / queries;
    double speedup = kdTotalMs > 0 ? bruteTotalMs / kdTotalMs : 0.0;

    json::Value out = json::Value::makeObject();
    out.set("queries", (double)queries);
    out.set("nodes", (double)graph->nodeCount());
    out.set("kdTreeTotalMs", kdTotalMs);
    out.set("kdTreeAvgMicros", kdAvgMicros);
    out.set("bruteTotalMs", bruteTotalMs);
    out.set("bruteAvgMicros", bruteAvgMicros);
    out.set("speedup", speedup);
    out.set("mismatches", (double)mismatches);
    out.set("kdTreeBuildMs", graph->kdTreeBuildMs());
    return jsonResponse(out);
}

// POST /api/places  {places:[{name, category, lat, lng}, ...]}
// Builds one k-d tree per category for nearest-place search.
static http::Response handlePlaces(const http::Request& req) {
    json::Value body;
    try { body = json::parse(req.body); }
    catch (const std::exception& e) { return errorResponse(std::string("Bad request body: ") + e.what()); }

    const json::Value* arr = body.find("places");
    if (!arr || !arr->isArray()) return errorResponse("Request must include a places array.");

    std::vector<PlaceIndex::Place> list;
    for (size_t i = 0; i < arr->arr->size(); i++) {
        const json::Value& v = (*arr->arr)[i];
        const json::Value* la = v.find("lat");
        const json::Value* lo = v.find("lng");
        if (!la || !lo || !la->isNumber() || !lo->isNumber()) continue;
        PlaceIndex::Place p;
        p.lat = la->asNumber();
        p.lng = lo->asNumber();
        if (!std::isfinite(p.lat) || !std::isfinite(p.lng)) continue;
        p.name = v.find("name") ? v.find("name")->asString() : "";
        p.category = v.find("category") ? v.find("category")->asString() : "";
        list.push_back(p);
        if (list.size() >= 500000) break;
    }

    // Build the new index first, without holding the lock, then swap it in.
    PlaceIndex* idx = new PlaceIndex();
    idx->build(list);
    json::Value out = json::Value::makeObject();
    out.set("count", (double)idx->places.size());
    out.set("buildMs", idx->buildMs);
    std::shared_ptr<Session> sess = getSession(req);
    if (!sess) { delete idx; return errorResponse("Server is busy with too many visitors. Try again in a few minutes.", 503); }
    {
        std::lock_guard<std::mutex> lock(sess->mu);
        delete sess->places;
        sess->places = idx;
    }
    return jsonResponse(out);
}

// POST /api/nearest  {lat, lng, category?, repeat?}
// Finds the nearest place with the k-d tree AND with a brute-force scan,
// timing both, so the page can show them side by side.
// Build the JSON for one nearest-place answer (place details, distance, time).
static json::Value nearestRunJson(const PlaceIndex& idx, int id, double micros, double lat, double lng) {
    const PlaceIndex::Place& p = idx.places[id];
    json::Value place = json::Value::makeObject();
    place.set("name", p.name);
    place.set("category", p.category);
    place.set("lat", p.lat);
    place.set("lng", p.lng);
    json::Value run = json::Value::makeObject();
    run.set("place", place);
    run.set("distanceMeters", geo::haversineMeters(lat, lng, p.lat, p.lng));
    run.set("lookupMicros", micros);
    return run;
}

static http::Response handleNearest(const http::Request& req) {
    std::shared_ptr<Session> sess = getSession(req);
    if (!sess) return errorResponse("Server is busy with too many visitors. Try again in a few minutes.", 503);
    std::lock_guard<std::mutex> lock(sess->mu);
    PlaceIndex* idx = sess->places;
    if (!idx || idx->places.empty()) return errorResponse("No places loaded yet. Upload a file that has named places.");

    json::Value body;
    try { body = json::parse(req.body); }
    catch (const std::exception& e) { return errorResponse(std::string("Bad request body: ") + e.what()); }
    if (!body.find("lat") || !body.find("lng")) return errorResponse("Request must include lat and lng.");

    double lat = body.find("lat")->asNumber();
    double lng = body.find("lng")->asNumber();
    std::string cat = body.find("category") ? body.find("category")->asString("") : "";
    int repeat = body.find("repeat") ? (int)body.find("repeat")->asNumber(1000) : 1000;
    if (repeat < 1) repeat = 1;
    if (repeat > 100000) repeat = 100000;
    // Ignore places this close to the query point, so starting AT a place finds
    // the next-nearest one instead of the place itself.
    std::string startName = body.find("startName") ? body.find("startName")->asString("") : "";
    double skipM = body.find("excludeMeters") ? body.find("excludeMeters")->asNumber(2.0) : 2.0;
    if (!(skipM >= 0)) skipM = 0;
    if (skipM > 1000) skipM = 1000;

    // Also ignore the same building listed twice: same name within 100 m of the start.
    std::vector<int> excluded = idx->excludedAt(lat, lng, startName, skipM, 100.0);

    size_t candidates = idx->groupSize(cat);
    if (candidates == 0) return errorResponse("There are no places in that category.");

    // The sink keeps the compiler from skipping repeated identical lookups.
    volatile long sink = 0;
    int kdId = -1, brId = -1;

    Clock::time_point t0 = Clock::now();
    for (int i = 0; i < repeat; i++) { kdId = idx->nearestKd(cat, lat, lng, excluded); sink = sink + kdId; }
    double kdMicros = microsSince(t0) / repeat;

    Clock::time_point t1 = Clock::now();
    for (int i = 0; i < repeat; i++) { brId = idx->nearestBrute(cat, lat, lng, excluded); sink = sink + brId; }
    double brMicros = microsSince(t1) / repeat;

    if (kdId < 0 || brId < 0) return errorResponse("There is no other place of that type to find.");

    json::Value kd = nearestRunJson(*idx, kdId, kdMicros, lat, lng);
    json::Value br = nearestRunJson(*idx, brId, brMicros, lat, lng);
    // Two different places at exactly the same distance still count as agreeing.
    double dKd = kd.find("distanceMeters")->asNumber();
    double dBr = br.find("distanceMeters")->asNumber();

    json::Value out = json::Value::makeObject();
    out.set("kdtree", kd);
    out.set("brute", br);
    out.set("candidates", (double)candidates);
    out.set("skipped", (double)excluded.size());
    out.set("sameResult", kdId == brId || std::fabs(dKd - dBr) < 1e-6);
    out.set("speedup", kdMicros > 0 ? brMicros / kdMicros : 0.0);
    return jsonResponse(out);
}

// Serve the Map Viewer HTML page at "/".

// --------------------------------------------------------------------------
// OpenStreetMap relay: POST /api/osm
// Some phones and networks cannot reach nominatim.openstreetmap.org or the
// Overpass mirrors directly. The page tries them directly first and, if that
// fails, asks THIS server to fetch the same data (this machine's network may
// be able to). Only these fixed hosts can be requested - it is not an open
// proxy - and curl is started WITHOUT a shell, so the query text can never be
// run as a command.
// --------------------------------------------------------------------------
static std::string urlEncode(const std::string& s) {
    static const char* hex = "0123456789ABCDEF";
    std::string out;
    for (size_t i = 0; i < s.size(); i++) {
        unsigned char c = (unsigned char)s[i];
        if (std::isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') out += (char)c;
        else { out += '%'; out += hex[c >> 4]; out += hex[c & 15]; }
    }
    return out;
}

// Runs curl (no shell). Returns false if curl could not run or the transfer failed.
// On success `status` is the HTTP status and `body` the response body.
static bool runCurl(const std::string& url, const std::string& postBody, bool isPost,
                    int& status, std::string& body, std::string& err) {
#ifdef _WIN32
    (void)url; (void)postBody; (void)isPost; (void)status; (void)body;
    err = "The OpenStreetMap relay is not available on Windows builds.";
    return false;
#else
    int inPipe[2], outPipe[2];
    if (pipe(inPipe) != 0) { err = "pipe failed"; return false; }
    if (pipe(outPipe) != 0) { close(inPipe[0]); close(inPipe[1]); err = "pipe failed"; return false; }
    pid_t pid = fork();
    if (pid < 0) { err = "fork failed"; return false; }
    if (pid == 0) {
        dup2(inPipe[0], 0); dup2(outPipe[1], 1);
        close(inPipe[0]); close(inPipe[1]); close(outPipe[0]); close(outPipe[1]);
        std::vector<std::string> a;
        a.push_back("curl"); a.push_back("-sS"); a.push_back("-L");
        a.push_back("--max-time"); a.push_back("60");
        a.push_back("--max-filesize"); a.push_back("100000000");
        a.push_back("-A"); a.push_back("RomulusRouter/1.0 (University of Rhode Island CSC 212 class project)");
        a.push_back("-H"); a.push_back("Accept: application/json");
        a.push_back("-w"); a.push_back("\n%{http_code}");
        if (isPost) {
            a.push_back("-X"); a.push_back("POST");
            a.push_back("-H"); a.push_back("Content-Type: application/x-www-form-urlencoded;charset=UTF-8");
            a.push_back("--data-binary"); a.push_back("@-");
        }
        a.push_back(url);
        std::vector<char*> argv;
        for (size_t i = 0; i < a.size(); i++) argv.push_back(const_cast<char*>(a[i].c_str()));
        argv.push_back(nullptr);
        execvp("curl", argv.data());
        _exit(127);                       // curl is not installed
    }
    close(inPipe[0]); close(outPipe[1]);
    size_t sent = 0;                      // the Overpass query is small, so this never fills the pipe
    while (isPost && sent < postBody.size()) {
        ssize_t w = write(inPipe[1], postBody.data() + sent, postBody.size() - sent);
        if (w <= 0) break;
        sent += (size_t)w;
    }
    close(inPipe[1]);
    std::string raw;
    char buf[65536];
    ssize_t r;
    while ((r = read(outPipe[0], buf, sizeof(buf))) > 0) raw.append(buf, (size_t)r);
    close(outPipe[0]);
    int st = 0;
    waitpid(pid, &st, 0);
    size_t nl = raw.rfind('\n');
    if (!WIFEXITED(st) || WEXITSTATUS(st) != 0 || nl == std::string::npos) {
        err = (WIFEXITED(st) && WEXITSTATUS(st) == 127) ? "curl is not installed on the server"
              : "the server could not reach OpenStreetMap (curl exit " + std::to_string(WIFEXITED(st) ? WEXITSTATUS(st) : -1) + ")";
        return false;
    }
    status = std::atoi(raw.c_str() + nl + 1);
    body = raw.substr(0, nl);
    return true;
#endif
}

static std::mutex g_nominatimMu;                 // Nominatim allows about 1 request per second
static Clock::time_point g_nominatimLast = Clock::now() - std::chrono::seconds(10);

static http::Response handleOsm(const http::Request& req) {
    json::Value body;
    try { body = json::parse(req.body); }
    catch (const std::exception& e) { return errorResponse(std::string("Bad request body: ") + e.what()); }
    std::string kind = body.find("kind") ? body.find("kind")->asString() : "";
    int status = 0; std::string out, err;

    if (kind == "nominatim") {
        std::string q = body.find("q") ? body.find("q")->asString() : "";
        if (q.empty() || q.size() > 300) return errorResponse("Missing or too long search text.");
        int limit = body.find("limit") ? (int)body.find("limit")->asNumber(5) : 5;
        if (limit < 1) limit = 1;
        if (limit > 10) limit = 10;
        std::string url = "https://nominatim.openstreetmap.org/search?format=jsonv2&limit=" + std::to_string(limit);
        const json::Value* vb = body.find("viewbox");
        if (vb && vb->isArray() && vb->arr->size() == 4) {
            std::string v;
            for (size_t i = 0; i < 4; i++) {
                double d = (*vb->arr)[i].asNumber(0);
                char nb[40]; std::snprintf(nb, sizeof(nb), "%.6f", d);
                v += (i ? "," : ""); v += nb;
            }
            url += "&bounded=1&viewbox=" + v;
        }
        const json::Value* poly = body.find("polygon");
        if (poly && poly->asBool(false)) url += "&polygon_geojson=1&polygon_threshold=0.0001";   // the place's real outline
        url += "&q=" + urlEncode(q);
        {
            std::lock_guard<std::mutex> lock(g_nominatimMu);   // one at a time, spaced 1.1 s apart
            double sinceMs = std::chrono::duration<double, std::milli>(Clock::now() - g_nominatimLast).count();
            if (sinceMs < 1100) std::this_thread::sleep_for(std::chrono::milliseconds((int)(1100 - sinceMs)));
            bool ok = runCurl(url, "", false, status, out, err);
            g_nominatimLast = Clock::now();
            if (!ok) return errorResponse(err, 502);
        }
        if (status != 200) return errorResponse("OpenStreetMap search answered with HTTP " + std::to_string(status), 502);
        return http::Response::make(200, "application/json", out);
    }

    if (kind == "overpass") {
        std::string query = body.find("query") ? body.find("query")->asString() : "";
        if (query.empty() || query.size() > 20000) return errorResponse("Missing or too long query.");
        static const char* mirrors[] = {
            "https://overpass-api.de/api/interpreter",
            "https://overpass.kumi.systems/api/interpreter",
            "https://overpass.private.coffee/api/interpreter"
        };
        std::string why;
        for (size_t m = 0; m < 3; m++) {
            if (runCurl(mirrors[m], "data=" + urlEncode(query), true, status, out, err) && status == 200)
                return http::Response::make(200, "application/json", out);
            why += (why.empty() ? "" : " | ");
            why += std::string(mirrors[m]).substr(8, std::string(mirrors[m]).find('/', 8) - 8) + ": " +
                   (err.empty() ? "HTTP " + std::to_string(status) : err);
            err.clear();
        }
        return errorResponse("Map data download failed on the server too: " + why, 502);
    }
    return errorResponse("Unknown kind.");
}

// --------------------------------------------------------------------------
// Shared maps (for the QR code): the page of the person who made the QR code
// uploads the map it is showing and gets back a short id. The QR code holds
// a link ending in #share=<id>. A phone that opens it downloads the same map
// from here (no OpenStreetMap download needed) and builds its OWN routing
// graph from it, so phones still never share routing state.
// Kept in memory only, at most MAX_SHARED_MAPS at once, for a few hours.
// --------------------------------------------------------------------------
struct SharedMap { time_t created; unsigned long seq; std::string body; };   // seq orders maps shared within the same second
static std::mutex g_shareMu;
static std::map<std::string, SharedMap> g_shared;
static unsigned long g_shareSeq = 0;
static const size_t MAX_SHARED_MAPS = 10;
static const size_t MAX_SHARED_BYTES = 30u * 1024u * 1024u;
static const time_t SHARED_MAP_SECONDS = 6 * 3600;

static std::string newShareId() {
    static const char* chars = "abcdefghjkmnpqrstuvwxyz23456789";   // no look-alike letters
    std::random_device rd;
    std::string id;
    for (int i = 0; i < 8; i++) id += chars[rd() % 31];
    return id;
}

// body: {"name": "...", "geojson": {...}}  ->  {"id": "abc123xy"}
static http::Response handleShare(const http::Request& req) {
    if (req.body.empty() || req.body.size() > MAX_SHARED_BYTES) return errorResponse("The map is empty or too large to share.");
    try { json::Value v = json::parse(req.body); if (!v.find("geojson")) return errorResponse("Missing geojson."); }
    catch (const std::exception& e) { return errorResponse(std::string("Bad request body: ") + e.what()); }
    std::lock_guard<std::mutex> lock(g_shareMu);
    time_t now = time(nullptr);
    for (std::map<std::string, SharedMap>::iterator i = g_shared.begin(); i != g_shared.end();) {
        if (now - i->second.created > SHARED_MAP_SECONDS) i = g_shared.erase(i); else ++i;
    }
    while (g_shared.size() >= MAX_SHARED_MAPS) {            // make room: drop the oldest
        std::map<std::string, SharedMap>::iterator oldest = g_shared.begin();
        for (std::map<std::string, SharedMap>::iterator i = g_shared.begin(); i != g_shared.end(); ++i)
            if (i->second.seq < oldest->second.seq) oldest = i;
        g_shared.erase(oldest);
    }
    std::string id = newShareId();
    while (g_shared.count(id)) id = newShareId();
    SharedMap m; m.created = now; m.seq = ++g_shareSeq; m.body = req.body;
    g_shared[id] = m;
    json::Value out = json::Value::makeObject();
    out.set("id", id);
    return jsonResponse(out);
}

// body: {"id": "abc123xy"}  ->  the stored {"name": ..., "geojson": ...}
static http::Response handleShared(const http::Request& req) {
    std::string id;
    try { json::Value v = json::parse(req.body); if (v.find("id")) id = v.find("id")->asString(); }
    catch (const std::exception&) { return errorResponse("Bad request body."); }
    std::lock_guard<std::mutex> lock(g_shareMu);
    std::map<std::string, SharedMap>::iterator it = g_shared.find(id);
    if (it == g_shared.end() || time(nullptr) - it->second.created > SHARED_MAP_SECONDS)
        return errorResponse("This shared map has expired. Ask for a new QR code.", 404);
    return http::Response::make(200, "application/json", it->second.body);
}

static http::Response serveStatic(const http::Request& req) {
    if (req.path != "/" && req.path != "/index.html" && req.path != "/Map Viewer.html")
        return http::Response::make(404, "text/plain", "Not Found");

    std::ifstream in(g_htmlPath, std::ios::binary);
    if (!in) {
        return http::Response::make(500, "text/plain",
                                    "Could not open the HTML page at: " + g_htmlPath);
    }
    std::ostringstream ss;
    ss << in.rdbuf();
    http::Response r;
    r.status = 200;
    r.contentType = "text/html; charset=utf-8";
    r.body = ss.str();
    return r;
}

int main(int argc, char** argv) {
    std::string host = "127.0.0.1";
    int port = 8080;
    g_htmlPath = "Map Viewer.html";

    // CLI: [port] [host] [--html path]
    for (int i = 1; i < argc; i++) {
        std::string a = argv[i];
        if (a == "--html" && i + 1 < argc) { g_htmlPath = argv[++i]; }
        else if (a == "--host" && i + 1 < argc) { host = argv[++i]; }
        else if (a == "--port" && i + 1 < argc) { port = std::atoi(argv[++i]); }
        else if (!a.empty() && std::isdigit((unsigned char)a[0])) { port = std::atoi(a.c_str()); }
        else host = a;
    }

    http::Server server;
    server.route("GET", "/", serveStatic);
    server.route("GET", "/index.html", serveStatic);
    server.route("GET", "/Map Viewer.html", serveStatic);
    server.route("POST", "/api/graph", handleGraph);
    server.route("POST", "/api/route", handleRoute);
    server.route("POST", "/api/benchmark", handleBenchmark);
    server.route("POST", "/api/places", handlePlaces);
    server.route("POST", "/api/nearest", handleNearest);
    server.route("POST", "/api/osm", handleOsm);
    server.route("POST", "/api/share", handleShare);
    server.route("POST", "/api/shared", handleShared);
    server.setDefault(serveStatic);

    if (!server.listen(host, port)) {
        std::cerr << "Failed to bind " << host << ":" << port << "\n";
        return 1;
    }

    std::cout << "Romulus Router server listening on http://" << host << ":" << port << "\n";
    std::cout << "Serving page: " << g_htmlPath << "\n";
    std::cout << "Open the URL above in your browser, then load a GeoJSON road network.\n";
    server.run();
    return 0;
}