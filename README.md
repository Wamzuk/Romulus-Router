# Romulus Router

Romulus Router is a route finder that runs on a map. You give it a map of roads and footpaths (a file, or just the name of a place), click an origin and a destination, and it draws the quickest walking route (plus a few alternatives).

The project also answers a question from our data-structures class: **how much faster is a k-d tree than a plain scan when finding the nearest road to a point?** The page can run both methods and show you the difference.

It also applies the same comparison to a second job: **finding the nearest place** (a coffee shop, a hospital, a bus stop...) to a point, using a k-d tree over the places in your map against a plain scan of all of them.

It has two parts:

- **A web page** (`Map Viewer.html`) that shows the map and the controls.
- **A C++ server** (in `server/`) that does the real work: building the road graph, finding the nearest road, finding the nearest place, finding routes, and timing everything.

You can also put the page on a phone: the page makes a **QR code** that opens the same map on someone's phone (see [Sharing with a QR code](#sharing-with-a-qr-code)).

> **Never used a terminal or GeoJSON before?** Follow [Quick start](#quick-start-5-minutes) exactly as written. You can learn the rest later.

---

## Contents

1. [What you need](#what-you-need)
2. [Quick start (5 minutes)](#quick-start-5-minutes)
3. [Using the page](#using-the-page)
4. [Sharing with a QR code](#sharing-with-a-qr-code)
5. [Use your own area](#use-your-own-area)
6. [Troubleshooting](#troubleshooting)
7. [What's in this repo](#whats-in-this-repo)
8. [How it works](#how-it-works)
9. [API reference](#api-reference)
10. [Glossary](#glossary)
11. [Credits and licenses](#credits-and-licenses)

---

## What you need

| You need | Why | How to check or get it |
|---|---|---|
| **macOS or Linux** (on Windows, use [WSL](https://learn.microsoft.com/windows/wsl/install)) | The server uses POSIX sockets, which Windows does not have natively. | |
| **A C++17 compiler** (`g++` or `clang++`) and **`make`** | To build the server. | Run `g++ --version` and `make --version`. If either is missing: on macOS run `xcode-select --install`; on Ubuntu/Debian run `sudo apt install build-essential`. |
| **A web browser** | To use the page. | Any modern browser. |
| **`curl`** *(optional)* | Lets the server download OpenStreetMap data for a phone or browser that can't reach OpenStreetMap itself (see [The server's OpenStreetMap fallback](#the-servers-openstreetmap-fallback)). Everything else works without it. | Run `curl --version`. It comes with macOS and most Linux systems. |
| **An internet connection** | The map tiles, place search and page libraries load from the internet. Loading an area by name (see [Use your own area](#use-your-own-area)) also downloads its roads from OpenStreetMap. | |
| **Python 3** *(optional)* | To run the small check script in [Option B](#option-b-build-a-file-from-overture-maps). | Run `python3 --version`. |

There is nothing else to install. The server uses only the C++ standard library.

---

## Quick start (5 minutes)

This runs the project on the included University of Rhode Island (URI) campus data.

**1. Get the code.** Clone the repository (or download it as a ZIP and unzip it), then open a terminal in the project folder.

**2. Build the server.**

```
cd server
make
```

This creates a program called `romulus_router`. It takes a few seconds. If you prefer CMake: `cmake -B build && cmake --build build`.

If you have built the project before, run `make clean && make` so you don't keep using an old build.

**3. Start the server.** Keep it in the `server` folder and run:

```
./romulus_router 8080 --html "../Map Viewer.html"
```

You should see:

```
Romulus Router server listening on http://127.0.0.1:8080
```

Leave this terminal window open. The server stops if you close it (or press `Ctrl+C`).

**4. Open the page.** In your browser, go to <http://localhost:8080>.

**5. Load the sample map.** Click **Load road network (.geojson)** in the left panel and choose `uri_roads_paths_places_boundary.geojson` from the project folder. The status line will tell you the network is ready (it also says how many footpath lines were loaded), and a purple outline will appear around the URI campus.

You're done. Continue with [Using the page](#using-the-page) to find your first route.

> **No file handy?** Skip step 5 and type a place name (for example `University of Rhode Island`) into the search box under the upload button, then click **Load**. See [Use your own area](#use-your-own-area).

> **Important:** always open the page through the server (`http://localhost:8080`). Double-clicking `Map Viewer.html` will show a map, but routing will not work because the page cannot reach the server.

**Shortcut:** `make run` (in the `server` folder) builds and starts the server in one step. Use `make run PORT=8081` to pick a different port.

---

## Using the page

1. **Load a map** (see step 5 above, or search for a place). You need to do this every time you restart the server, because the server keeps the roads in memory only. Each browser tab has its **own** map on the server, so two people (or two tabs) can load different places at the same time without affecting each other's routes. The server forgets a tab's map after 30 minutes without use, so if an old tab says "No road network loaded yet", just load the map again.
2. **Choose an origin.** Click the **Origin** box (the green dot) and type at least 3 letters of a place (for example, a building name), then click a suggestion. You can also type coordinates like `41.4859, -71.5265`. Suggestions come from the places in your loaded data and from OpenStreetMap's Nominatim search, and only places inside the purple outline are offered.
3. **Choose a destination** the same way, in the **Destination** box (the checkered flag).
4. **Pick how the nearest road is found.** The two buttons are:
   - **K-d tree**: the fast method (the default).
   - **Alternative**: the brute-force method, which checks every road point one by one.
5. **Click Find route.** The quickest walking route is drawn on the map, and any alternatives are listed so you can click between them. The route you select is drawn thick and solid, and the others are thinner and faded. Each route shows its distance and walking time.
6. **Click Compare** to run *both* methods on the same trip and open a screen of charts that compare their speed. It also runs a benchmark of many random lookups and confirms the two methods always pick the same road point.
7. **Clear both points** starts over with a new origin and destination.
8. **Find the nearest place.** Once your map is loaded, a **Nearest place** panel appears under the route buttons. Choose a type of place from the list (for example *Hospital*, or *Any place*), set an **Origin**, and click **Find nearest**. The nearest matching place is marked on the map with a dashed line from your origin. The panel shows its distance (in a straight line), the lookup time of the k-d tree and of brute force, how many places were searched, and whether both methods picked the same place. Click **Use as destination** to route to it. See [Nearest place](#nearest-place) for how the types are chosen.

What the page also does for you:

- **Walking routes use footpaths.** Routes follow roads *and* footpaths, paths and steps, at walking speed, so they can cut across a quad instead of going around it. This needs a map that contains footpaths (see [Use your own area](#use-your-own-area)); the roads-only sample has none. The page always asks for walking routes. Driving is available through the [API](#api-reference).
- **Phones and tablets get a search-only layout.** On a narrow screen (720 pixels wide or less) or a touch screen, the page hides the **Load road network (.geojson)** box and shows only the place search, with a shorter prompt. The **QR code** button is also hidden there, because phones are the ones scanning it.
- **Timings change a little every time.** The microseconds shown on the Compare screen are measured live, so they vary from click to click. The nodes, route shape, distance and time stay the same. Don't worry if the numbers move.
- **Purple outline:** after you load a map, the page outlines the area your data covers and dims the map outside it. If your file has a boundary polygon, the outline follows it. If not, the outline is a rough shape around all the points. A map loaded by place name follows the place's own outline when OpenStreetMap has one (for example the University of Rhode Island campus); for a big place that was cut to its central area, or a tiny place such as one building, it is a plain rectangle around the area that was loaded. To turn the dimming off, set `DIM_OUTSIDE` to `false` in the "Outline of the loaded network" section of the page's script.

### Using it from a phone or another computer (optional)

The C++ server can't run on a phone, but a phone can use the page while the server runs on your computer:

1. Put both devices on the same Wi-Fi.
2. Start the server so it accepts other devices: `./romulus_router 8080 --host 0.0.0.0 --html "../Map Viewer.html"`.
3. Find your computer's local IP address (for example `192.168.1.42`; on Windows run `ipconfig`).
4. On the phone, open `http://192.168.1.42:8080`.

A firewall may need to allow port 8080, and campus Wi-Fi often blocks device-to-device traffic (a home network or a phone hotspot works better). With WSL you may also have to forward the port from Windows. Only use `--host 0.0.0.0` on a network you trust, because everyone on it can reach the server.

---

## Sharing with a QR code

On a computer, the page has a **QR code** button at the top right (to the left of the zoom buttons; on narrower windows it sits under them). It opens a popup with a QR code that anyone can scan with a phone camera.

### What the popup does

- **The address box** shows what the code contains. You can edit it, and the code updates as you type.
- **Show the map I'm looking at on the phone** (a tick box, on by default, only shown once a map is loaded). When it is ticked, the code opens **the same map** on the phone. See [How the shared map works](#how-the-shared-map-works).
- **Use this page's address** clears the tick and puts the plain website address back.
- **Copy link** and **Download PNG** copy the address or save the code as an image.
- If the address starts with `localhost`, the popup warns you: a phone can't open `localhost`, because that means "this device". Open the page through your public address first (see below), or paste that address into the box.

### Putting the server on the internet

A QR code is only as good as the address inside it. A phone on mobile data or another network can't reach `localhost`, or the local Wi-Fi address from [Using it from a phone or another computer](#using-it-from-a-phone-or-another-computer-optional), so you need a public address. Pick one:

| Way | Good for | Notes |
|---|---|---|
| **VS Code or GitHub Codespaces port forwarding** | Quick demos | Start the server, open the **Ports** tab, find port `8080`, right-click it, and choose **Port Visibility → Public** (a globe icon shows it worked). Copy the forwarded address. If it is left on **Private**, everyone who opens it is asked to sign in to GitHub. The address lasts only while the server and your Codespace or VS Code session are running, and it can change if you create a new one. |
| **A tunnel** (ngrok, Cloudflare Tunnel) | A steadier address | ngrok's free plan gives one fixed address. Cloudflare Tunnel with your own domain gives a custom one. Both forward to port `8080` on your machine. |
| **A hosting service** (Render, Fly.io, a small server) | An address that stays up when your computer is off | You deploy the C++ server there. |

Tips:

- Open the page through the **public** address on your own computer (not `localhost`) before you make the code, so the QR code carries that address.
- Some tunnels show a one-time warning page to first-time visitors. The code's link carries the shared map in a `?share=` part of the address, which should survive that page (this hasn't been tested on every tunnel, so scan a code on a real phone before you rely on it).
- **A public address is open to anyone who has it.** Share it only with people you trust, and close the port or stop the server when you are done.
- School and work networks sometimes block tunnels or OpenStreetMap. If the phone can't load anything, try mobile data on the phone.

### How the shared map works

It is a copy of the map **at the moment you open the popup**, not a live mirror.

1. When you open the popup with the tick box on, the page sends the map you have loaded to the server (`/api/share`). The server keeps it in memory and gives back a short ID.
2. The code holds your address plus `?share=` and that ID, for example `https://your-address/?share=k7m2p9xa`.
3. When a phone scans it, the page sees the ID, fetches the map from your server (`/api/shared`) and loads it. **The phone does not download anything from OpenStreetMap**, so it is fast and works even if the phone's network blocks OpenStreetMap.
4. The phone builds its **own** routing data from the map, so routes on the phone never affect yours.

What is **not** shared: your origin and destination points and any route you have drawn. Only the map. If you load a different place on your computer afterwards, the phone keeps the old one until you make a new code.

How long it lasts:

- A shared map is kept on the server for **6 hours**, and only the **10 most recent** are kept (sharing an 11th removes the oldest). Each can be up to 30 MB.
- Restarting the server removes all of them. An old code then says "This shared map has expired. Ask for a new QR code."
- The link also still works as `#share=ID`, but `?share=ID` is what the popup makes.

The QR generator is built into the page, so it works without loading anything extra from the internet.

---

## Use your own area

There are two ways to get a map of another place. **Option A is the easiest** and needs no files.

### Option A: load a place by name (no files)

Under the upload button there is a search box, **Or search a place to load from OpenStreetMap**.

1. Type a place name, such as `University of Rhode Island` or `Providence College`, and press **Enter** or click **Load**.
2. If several places match, a short list appears. Click the one you meant. A single match loads right away.
3. The page downloads the roads, footpaths and named buildings in that area from OpenStreetMap, sends them to the server, and zooms to the result. A purple outline marks the place: its real shape when OpenStreetMap has one, otherwise a rectangle around the area that was loaded. The download covers the whole rectangle around the place, so a few roads just outside a campus shape are loaded too (they show dimmed). A large area is downloaded in smaller pieces (tiles of about a mile, up to three at a time, each starting on a different server) and then merged, and the status line shows the progress, for example "part 2 of 4".

Good to know:

- **Size limit.** The area is capped at about **2 miles across**, because a whole city is too much for the free OpenStreetMap servers and for the server's 64 MB request limit. A small place such as a campus loads its own area (at least about half a mile across). A big place such as Boston loads only its **central 2 miles**. To load a different part, search for a specific neighborhood, campus or street instead.
- **What is loaded.** Roads, footpaths, paths, steps and cycleways (private and no-access ways are skipped), plus named buildings and amenities, which become searchable places. Roads that run beyond the area are trimmed at its edge.
- **It needs the internet**, and it can be slow or fail when the free OpenStreetMap servers are busy. For each part the page starts with one server and brings in the next one after a few seconds if it is slow (or at once if it fails). The first answer wins. A part that fails is tried again, up to three times in all, starting on a different server each time. If the browser cannot reach OpenStreetMap at all, the page asks the C++ server to download the data instead (see [The server's OpenStreetMap fallback](#the-servers-openstreetmap-fallback)). If everything fails, the error message says why, for example `HTTP 429` (too many requests), `HTTP 504` (timed out) or `Failed to fetch` (blocked).
- **Places you have loaded are remembered on that device** for 7 days, so loading the same place again there is instant (see [Saved on your device](#saved-on-your-device)).
- **The data is not kept on the server.** OpenStreetMap data is edited by volunteers all the time, so the same search can give slightly different results on different days (and a copy saved in your browser can be up to a week old). If you need identical data every time (for example for repeatable benchmark numbers), use a file (Option B, or the included samples).

#### Saved on your device

Each downloaded part is saved in your browser's own storage (IndexedDB), under the exact area that was requested.

- A saved part is used for **7 days**; after that it is downloaded again. The page does not delete expired parts itself, so they stay until the browser clears them.
- Every device and browser has its own saved places. Saving a place on your computer does nothing for your phone.
- Private or incognito tabs lose it when the tab closes, and a browser can clear a site's saved data when the device is low on space. If storage is refused, everything still works, just without the shortcut.
- It is matched by area, so a different search wording that picks a slightly different area (for example `URI` and `University of Rhode Island`) can download again. Choosing the same result from the list always matches.
- There is no limit in the page itself. How many places fit depends on the browser's storage allowance for the site.

#### The server's OpenStreetMap fallback

Some phones and networks cannot reach OpenStreetMap's servers directly, so the page cannot download a place on its own. When a download or place search fails in the browser, the page asks the C++ server to fetch the same data (`/api/osm`) and send it back.

- It only helps if the **computer running the server** can reach OpenStreetMap. If that computer's network blocks it too, the error says so: the message ends with something like `server fallback: the server could not reach OpenStreetMap (curl exit 6)`. Exit 6 means the name lookup (DNS) failed, which usually means that computer has no working internet or its network blocks the site.
- The server starts `curl` to do the download, so `curl` must be installed on that computer. It works on Linux, macOS and WSL. A server built natively on Windows answers that the fallback is not available.
- It is not an open proxy. The server only contacts `nominatim.openstreetmap.org` and the three Overpass servers the page already uses, builds the web addresses itself, and spaces place searches at least 1.1 seconds apart to follow OpenStreetMap's usage rules.
- The map you get is the same either way. The fallback is only a different route to the same data.



### Option B: build a file from Overture Maps

This option makes a **GeoJSON file** in the same shape as the samples, using [Overture Maps](https://overturemaps.org/) data (free and covers most of the world). Use it when you want a file you can keep and reuse.

#### What the finished file looks like

It is one GeoJSON `FeatureCollection` with three kinds of feature, in this order:

| Part | Count in the footpath sample | Shape | What it is used for |
|---|---|---|---|
| Roads and footpaths | 876 (347 roads + 529 footpaths) | `LineString` | The routing graph, and the lines on the map. |
| Places | 260 | `Point` | Named places you can search for in the Start and End boxes. |
| Boundary | 1 | `Polygon` | The purple outline around your area. |

Only the roads are required for routing. The footpaths, places and boundary are optional extras. Without footpaths, walking routes follow roads only.

#### Step 1: Download the data from Overture Maps

You need up to three downloads: **transportation** (roads and footpaths), **places** (optional), and a **land-use layer** (optional, for a clean outline).

**Option 1: in your browser (no install).**

1. Go to <https://explore.overturemaps.org/>.
2. Pan and zoom to your area. **Keep it small** (a campus or a small town), since the server loads all of it into memory.
3. Open the **Inspect** tab and do this:
   - **Transportation** (`segment`) for roads and footpaths.
   - **Places** for named places.
   - Keep the preselected layers turned on
4. Click **Download Visible**. You get one GeoJSON file per layer plus a `metadata.json`.
5. For the boundary, find your polygon's ID first (see [Step 2](#step-2-optional-pick-the-boundary-polygon)), then turn off the other layers, expand **Base**, leave only **Land Use** checked, zoom so your whole area is on screen, and click **Download Visible** again.

**Option 2: command line (needs Python).**

```
pip install overturemaps
overturemaps download --bbox=WEST,SOUTH,EAST,NORTH -f geojson --type=segment -o segments.geojson
overturemaps download --bbox=WEST,SOUTH,EAST,NORTH -f geojson --type=place -o places.geojson
```

`WEST,SOUTH,EAST,NORTH` are the four edges of a box around your area, as longitude/latitude numbers. If `pip` is "not recognized", Python is not installed or not on your PATH. On Windows try `py -m pip install overturemaps`, or install Python from python.org and tick "Add python.exe to PATH".

> The raw downloads are **not** ready to use. Overture's properties are much more detailed than the router needs. Step 3 turns them into the simple format below.

#### Step 2 (optional): Pick the boundary polygon

The outline needs **one** polygon for your area, such as a campus, town, or park. Skip this step if a rough outline is fine.

1. In Overture Explorer, click the shaded area you want. The page address changes to something like `...?feature=base.land_use.06ea2b60-d724-34ca-bdc1-40ed716559c9#...`.
2. The long code after `base.land_use.` is the polygon's **ID**. Copy it. (This example is the URI campus polygon used in the sample files.)

Do **not** load the whole land-use download into the page. It contains hundreds of polygons (grass, pitches, lots...) and you would get a pile of outlines. You only want the one with your ID.

Other kinds of areas, such as a town or county, live in the **Divisions** layer instead of Base. The idea is the same: click the area, copy its ID, download that layer.

#### Step 3: Combine the files into one

Use the following method.

##### Easiest: ask Claude to do it

1. Go to [claude.ai](https://claude.ai) and start a new chat.
2. Upload your downloaded files (roads, places, and the Land Use file).
3. Paste this message. **Replace `PASTE-THE-ID-HERE` with your polygon ID from Step 2** (or delete the Boundary bullet if you skipped Step 2):

   > I downloaded these files from Overture Maps: a Transportation (segment) file, a Places file, and a Base > Land Use file. Please combine them into one GeoJSON file for my Romulus Router project, in the same format as `uri_roads_paths_places_boundary.geojson`:
   >
   > - **Roads and footpaths:** keep the drivable `LineString` segments (classes `motorway`, `trunk`, `primary`, `secondary`, `tertiary`, `residential`, `unclassified`, `service`, `living_street`) **and** the walking paths (classes `footway`, `pedestrian`, `path`, `steps`, `cycleway`). Remove ferries and roads closed to cars. Give each segment only these properties: `highway` and `class` (the same class value), `overture_id`, `name` (only if it has one), `maxspeed` (only if known, as `"25 mph"` for miles per hour or a bare number for km/h), and `oneway: "yes"` (only for one-way roads).
   > - **Places:** keep them as `Point` features with only `name`, `kind` set to `"place"`, `category` (the place's primary category as plain text, such as `coffee_shop` or `hospital`, only if known), and `address` (only if known).
   > - **Boundary:** from the Land Use file, take only the single polygon with ID `PASTE-THE-ID-HERE` and keep it exactly as downloaded, including its `id`.
   > - Put the features in this order: roads and footpaths, places, then the boundary polygon. Save it as `network_with_boundary.geojson`, and tell me how many of each feature are in it.

   For a driving-only file, delete the "and the walking paths" part of the first bullet.

4. Download the file Claude gives you. Check that the counts it reports look sensible for your area (for example, hundreds of roads for a campus, not zero).

#### Step 4: Check the file, then load it

Optional but recommended. This prints how many of each feature your file has:

```python
import json, collections
d = json.load(open("your_file.geojson"))
print(collections.Counter(f["geometry"]["type"] for f in d["features"]))
print(collections.Counter(f["properties"].get("class") for f in d["features"] if f["geometry"]["type"] == "LineString"))
```

For `uri_roads_paths_places_boundary.geojson` you should see `LineString: 876`, `Point: 260`, `Polygon: 1`, and classes such as `footway: 489`. For the roads-only `uri_roads_places_boundary.geojson` you should see `LineString: 265`, `Point: 217`, `Polygon: 1`. If there are no `LineString`s, there is nothing to route on.

Start the server as in the [Quick start](#quick-start-5-minutes), then use **Load road network (.geojson)** to load your file. The server ignores points and polygons when it builds the road graph, so leaving the places and boundary in the file is safe. The page sends the places to the server separately, for [nearest-place search](#nearest-place). When it skips a polygon, it says so in the status line. If your file has footpaths, the status line also says how many footpath lines were loaded.

---

## Troubleshooting

| What you see | What it means and how to fix it |
|---|---|
| `make: command not found` or `g++: command not found` | The build tools are missing. macOS: `xcode-select --install`. Ubuntu/Debian: `sudo apt install build-essential`. |
| `fatal error: minheap.hpp: No such file or directory` (or the same for `bst.hpp`) | A header file is missing or misnamed. All of `minheap.hpp`, `bst.hpp`, `graph.hpp`, `places.hpp`, `geo.hpp`, `json.hpp` and `http.hpp` must be in the `server` folder, and they must end in `.hpp`, not `.cpp`. |
| `Failed to bind 127.0.0.1:8080` | Something else is already using port 8080. Start the server on another port, for example `./romulus_router 8081 --html "../Map Viewer.html"`, and open `http://localhost:8081`. |
| Browser says it can't connect to `localhost:8080` | The server isn't running. Start it again and leave its terminal open. |
| The page shows "Could not open the HTML page at: ..." | The `--html` path is wrong. Run the command from inside the `server` folder, with `"../Map Viewer.html"` exactly as shown (keep the quotes, because the file name has a space). If your file is named `Map_Viewer.html` (with an underscore), use that name instead. |
| The page looks like an old version after you replaced the HTML file | Your browser is showing a cached copy. Hard-refresh with `Ctrl+Shift+R` (`Cmd+Shift+R` on a Mac). The server reads the HTML file from disk on every page load, so you don't need to rebuild or restart it. |
| The map is blank or has no streets | The map tiles load from the internet. Check your connection. |
| Loading a file or finding a route does nothing | You probably opened the page by double-clicking the HTML file. Open `http://localhost:8080` instead. |
| "No road network loaded yet. Upload a GeoJSON file first." | The server has no roads **for this browser tab**. Load a file or search for a place. You must reload every time you restart the server, and also if a tab has been idle for 30 minutes or you opened the page in a new tab. |
| "Server is busy with too many visitors. Try again in a few minutes." | The server keeps a separate map for each tab, up to 50 at once, and idle ones are removed after 30 minutes. Wait a few minutes, or restart the server. |
| "The file is not valid JSON" | The file isn't valid GeoJSON. Re-download it, or re-run the combine step. |
| "No route exists between these points on the loaded network." | The two points snapped onto roads or paths that aren't connected to each other (for example a separate parking lot, or a footpath that doesn't join the road). Choose different points. |
| Routes follow roads and never use footpaths | Check the status line after loading: it should say "Loaded N footpath line(s)". If it doesn't, the file has no footpaths (the roads-only sample doesn't), or you are running an old server build, so run `make clean && make` and restart. |
| "Could not download from OpenStreetMap (...)" or "Could not search OpenStreetMap (...)" | The free OpenStreetMap servers were busy, slow or unreachable. The text in brackets says why (for example `HTTP 429` or `HTTP 504` means they are overloaded, and `Failed to fetch` means the request was blocked, for example by a VPN, an ad blocker or a school network). The page then tries the server's fallback, so the message may end with `server fallback: ...`; see the next rows. Check your connection, wait a minute and try again, or search a smaller place. If it keeps failing, lower `OSM_MAX_LAT_SPAN` and `OSM_MAX_LNG_SPAN` in the page's script, or load a file instead. |
| `server fallback: could not reach the server` | The phone or browser can't reach your C++ server, so the fallback couldn't run. Check that the server is still running and, if you use a forwarded address, that the port is still set to **Public**. |
| `server fallback: the server could not reach OpenStreetMap (curl exit 6)`, or `curl: (6) Could not resolve host` printed in the server's terminal | The computer running the server can't look up OpenStreetMap's addresses. Test it there: `curl -sS https://nominatim.openstreetmap.org/search?q=URI\&format=json`, or `nslookup overpass-api.de` on Windows. If those fail, the problem is that computer's network (broken DNS, a filter, no internet), not this project. Reconnect or switch networks; with WSL, run `wsl --shutdown` in Windows and reopen it. Loading a GeoJSON file works without OpenStreetMap. |
| `server fallback: curl is not installed on the server` | Install `curl` on the computer running the server (`sudo apt install curl`). |
| "No place found for ..." | OpenStreetMap's search didn't recognise the name. Try a more specific or differently spelled name. |
| A big city only loaded part of the city | That is expected. Areas are capped at about 2 miles across. Search a specific neighborhood to load another part. |
| The timings on the Compare screen change every click | They are measured live, so they vary a little each time. The route and distances don't change. |
| The **Nearest place** panel is missing | Your file has no named places. Load a file with `Point` places, or load an area by name, which includes named buildings and amenities. |
| **Find nearest** is greyed out | Set an **Origin** first, and make sure a map is loaded and the server is running. |
| "There is no other place of that type to find." | Your origin is the only place of that type. Choose "Any place" or a different type. |
| "There are no places in that category." | The server was restarted since the page loaded its places. Reload the map. |
| Search suggestions don't appear | Type at least 3 characters, and wait a second between searches. Place search needs the internet. |
| `CreateProcess(NULL, g++ ...) failed. The system cannot find the file specified.` (Windows) | There is no C++ compiler on this PC (or it isn't on the PATH). The project is built for Linux and macOS, so on Windows use [WSL](https://learn.microsoft.com/windows/wsl/install) or a Codespace, as in [What you need](#what-you-need). |
| The **QR code** button is missing | It is hidden on phones and tablets (a screen 720 pixels wide or less, or a touch screen). On a computer, hard-refresh with `Ctrl+Shift+R` in case an old copy of the page is cached. |
| The QR popup warns that the address only works on this computer | You opened the page through `localhost`. Open it through your public address instead, or paste that address into the popup's box. |
| A phone that scans the code still downloads the map (or shows an empty page) | Open the popup **after** the map is loaded, check **Show the map I'm looking at on the phone** is ticked, and scan the code shown. The note under the code should say "Scanning opens this same map on the phone". Make sure the server was rebuilt after updating `main.cpp` (`make` saying "up to date" can mean it wasn't), and that the phone's address ends in `?share=` followed by 8 characters. Typing the address by hand, or using an old bookmark, opens the plain page. |
| The popup says "Could not share the map (...)" | The server couldn't store the map. The text in brackets says why: an older server build without sharing, a map over 30 MB, or the server not running. The code still works but opens the plain page. |
| "This shared map has expired. Ask for a new QR code." | Shared maps last 6 hours, only the 10 most recent are kept, and a server restart clears them. Open the popup again for a new code. |
| The forwarded address asks for a GitHub sign-in | The port is set to **Private**. In VS Code's **Ports** tab, right-click the port, choose **Port Visibility → Public**, and test in a private window. |

---

## What's in this repo

```
Map Viewer.html                          the web page (also holds the QR code generator)
uri_roads_paths_places_boundary.geojson  sample data: URI campus, roads + footpaths
uri_roads_places_boundary.geojson        sample data: URI campus, roads only
server/
  main.cpp                               the server: endpoints, per-visitor sessions, routing, nearest place, benchmark,
                                         OpenStreetMap fallback, shared maps for the QR code
  graph.hpp                              road graph, k-d tree, brute force, Dijkstra routing
  minheap.hpp                            binary min-heap (the priority queue for Dijkstra)
  bst.hpp                                binary search tree that merges points shared by roads
  places.hpp                             nearest-place search: a k-d tree per type of place
  geo.hpp                                distance, speed and walking helper functions
  json.hpp                               a small built-in JSON reader/writer
  http.hpp                               a small built-in web server
  Makefile, CMakeLists.txt               two ways to build
```

Both samples cover the University of Rhode Island campus.

- **`uri_roads_paths_places_boundary.geojson`** (recommended): 876 lines (347 drivable roads and 529 footpaths: 489 footways, 25 paths, 12 steps and 3 cycleways), 260 named places and the campus boundary polygon, 1,137 features in total. It builds a graph of 4,404 nodes and 10,226 edges.
- **`uri_roads_places_boundary.geojson`**: 265 drivable roads, 217 named places and the boundary polygon, 483 features in total. It builds a graph of 1,333 nodes and 2,940 edges. It has no footpaths, so walking routes follow roads only.

The roads-only file was converted from Overture Maps, release `2026-10-21.0`.

---

## How it works

In plain words: when you load a map, the server turns it into a **graph**, which is a network of points (where roads and paths meet or bend) joined by lines (road and path pieces). When you click a spot on the map, the server finds the **nearest point on that network**, then searches the graph for the quickest way between your two points.

| Part | What it does |
|---|---|
| **Graph builder** | Turns the loaded GeoJSON into a routing graph. Each `LineString` vertex becomes a node (endpoints that coincide are merged into one intersection, found with a binary search tree in `bst.hpp`); consecutive vertices become edges. Edge length is the great-circle (haversine) distance. Each edge stores a driving time (from the road's `maxspeed`, falling back to a default speed for its road class), a walking time, and flags saying whether cars and walkers may use it. `oneway: yes` roads are one-way for cars only. Polygons and points are ignored for routing. |
| **k-d tree** | A balanced 2-D k-d tree over the nodes (built once and timed). It is a binary search tree whose levels alternate between comparing x and y. It is built by merge-sorting the points on the level's axis and putting the median in the node, so it stays short. It finds the nearest node in O(log n) time on average, which is how a clicked point is snapped onto the network. |
| **Brute force** | The O(n) baseline: check every node. It always returns the same node as the k-d tree, so the two can be compared directly. |
| **Routing** | Dijkstra's algorithm over travel time finds the quickest route, using the binary min-heap in `minheap.hpp` as its priority queue and a stack to put the path in start-to-end order. Alternatives come from re-running it with the previous route's edges penalised, then removing duplicates and ranking the results with an insertion sort. |
| **Nearest place** | Finds the closest named place (optionally of one type) to a point. The server builds one k-d tree per type of place, plus one for "any place", and compares it with a brute-force scan of the same set. See [Nearest place](#nearest-place). |
| **Benchmark** | Runs many random nearest-node queries through both methods, reports total and average time and the speedup, and confirms the two methods agree on every query. |

### Data structures from CSC 212

The server code is written with the data structures from the course, in the same style as the lecture code (private `m_` data members, `nullptr`, a public method plus a private recursive `_helper`, and `= delete` on copying).

| Where | Data structure or algorithm | Lecture |
|---|---|---|
| `graph.hpp`: adjacency list, node lists | `std::vector` (dynamic array) | Dynamic arrays |
| `graph.hpp`: `KdTree` | Binary search tree with recursive build, search and destructor | Binary search trees |
| `graph.hpp`: `KdTree::merge_sort` | Merge sort, to find each median | Analysis of recursive algorithms |
| `minheap.hpp`: `MinHeap` | Binary heap (`sift_up`, `sift_down`) used as a priority queue | Priority queues, binary heaps |
| `graph.hpp`: `Graph::dijkstra` | Dijkstra's algorithm, with a `std::stack` to reverse the path | Stacks |
| `graph.hpp`: `Graph::routes` | Insertion sort of the final routes | Analysis of recursive algorithms |
| `bst.hpp`: `CoordBST` | Binary search tree, to merge points that two roads share | Binary search trees |

Two details differ slightly from the lecture code: the heap breaks equal costs by node number so results repeat from run to run, and `CoordBST` is a plain, unbalanced BST. On the URI sample it has 4,404 nodes and a height of 113, but if points arrived in sorted order it would turn into a chain.

The server handles each request on its own thread. Each browser tab gets its own **session**, meaning its own graph and places, identified by a random ID the page sends with every request (the `X-Session-Id` header; the page keeps it in the tab's `sessionStorage`). So visitors never see each other's maps. Each session has its own mutex, so one request at a time uses a given visitor's graph, and a slow benchmark from one visitor doesn't block the others. A session is removed after 30 minutes without use, and at most 50 exist at once. Shared maps for the QR code are stored separately (see [How the shared map works](#how-the-shared-map-works)). The files `http.hpp`, `json.hpp` and `geo.hpp` are plumbing that the course doesn't cover.

The page does all the drawing. Every graph, k-d tree, snapping, routing and timing calculation happens in C++, so the comparison is measured fairly. When you load a place by name, the page downloads the data from OpenStreetMap (or asks the server to, if the browser can't) and converts it to GeoJSON, then sends it to the server exactly as if you had uploaded a file.

### Nearest place

This is the same k-d tree versus brute-force comparison as the road snap, but over **places** instead of road nodes. It matches the course idea of finding the nearest coffee shop, hospital or bus stop among thousands of map points.

- **What counts as a place.** Every named point in your file, and every named building. Roads and the boundary outline are not places. The page collects them when a file loads and sends them to the server (`/api/places`), separately from the road graph.
- **Where the types come from.** The page uses a place's `category`, `amenity`, `shop`, `tourism` or `leisure` property, or Overture's `categories.primary`, if it has one. Places loaded by name from OpenStreetMap keep their `amenity`, `shop`, `tourism` or `leisure` tag, so they get types like *Cafe* or *Hospital*. A place with no type is grouped with other places that share its name (so two Dunkin' shops form a *Dunkin'* group), and anything left is *Other*. The two sample files have no type property, so in them you will mostly see *Any place*, *Other* and repeated names. To get proper types in your own file, add a `category` property to each place (see [Step 3](#step-3-combine-the-files-into-one)).
- **How it searches.** The k-d tree and the brute-force scan look at exactly the same set of places and use the same flat projection as the road snap, so they should always agree. The result says whether they did.
- **The place you start at is skipped.** If your origin is a place (for example you picked *Tyler Hall*), the search finds the nearest *other* place instead of returning the one you are standing on. Any place within 2 metres of the origin is ignored, and so is any place with the *same name* within 100 metres (the same building listed twice, such as an outline and a separate point). Both the k-d tree and brute force skip the same places, and the result says how many were skipped.
- **Distance.** The distance shown is in a straight line from your origin. It is not a walking distance. Use **Use as destination** and **Find route** for that.
- **Small data.** With only a few dozen places, brute force can be as fast as the k-d tree or faster, since the tree has setup overhead. The page says so when that happens. The k-d tree wins as the number of places grows.

### Walking and driving

The server can route two ways, chosen by the `mode` setting of `/api/route`:

| Mode | Roads | Footpaths, paths, steps, cycleways | One-way streets | Speed |
|---|---|---|---|---|
| **walk** (the default, and what the page uses) | Allowed, except motorways | Allowed | Ignored (walkers can go either way) | About 5 km/h (3 km/h on steps) |
| **drive** | Allowed | Not allowed | Respected | The road's `maxspeed`, or a default for its road class |

Known limitations:

- Footpaths only connect where two lines share an exact coordinate. If a path stops just short of a road in the data, the router can't cross there.
- Clicked points snap to the nearest node of any kind. In drive mode that can be a footpath node cars can't reach, which gives "No route exists". The page doesn't offer drive mode, so this only affects direct API calls.
- Walking speed is flat. Hills and surfaces aren't taken into account.

**Command line options** (all optional): `./romulus_router [port] [--host H] [--html PATH]`. The port defaults to `8080`, the host to `127.0.0.1` (this computer only), and the HTML path to `Map Viewer.html`.

**Libraries used by the page** (loaded from the internet, nothing to install): Leaflet, MapLibre GL JS with its Leaflet plugin, and Turf.js. The map style is OpenFreeMap's "liberty" style.

---

## API reference

You don't need this to use the project. It is here for anyone who wants to call the server directly.

**Sessions.** Send an `X-Session-Id` header (up to 64 characters, for example a random UUID) with `/api/graph`, `/api/route`, `/api/places`, `/api/nearest` and `/api/benchmark`. Each ID has its own graph and places. Requests without the header all share one session called `anonymous`. If the server already has 50 sessions, a new one gets `503`. Failures of the OpenStreetMap fallback return `502`.

| Endpoint | Request | Response |
|---|---|---|
| `GET /` | none | The `Map Viewer.html` page. |
| `POST /api/graph` | raw GeoJSON text | `{ nodes, edges, kdTreeBuildMs, speedInfoFound, warnings[] }` (warnings mention ignored polygons and the number of footpath lines loaded) |
| `POST /api/route` | `{ start:{lat,lng}, end:{lat,lng}, method, alternatives, repeat, mode }`. `mode` is `"walk"` (default) or `"drive"`. | per-method `run` objects with `snappedStart/End`, `routes[]`, and timings; `method: "both"` adds `lookupSpeedup` and `sameResult` |
| `POST /api/places` | `{ places:[{ name, category, lat, lng }, ...] }` | `{ count, buildMs }`. Builds the nearest-place search. The page calls this each time a file loads. |
| `POST /api/nearest` | `{ lat, lng, category, repeat, excludeMeters }`. An empty or missing `category` means any place. Places within `excludeMeters` of the point are ignored (default 2, use 0 to include everything), as are places named `startName` within 100 m of it. Both are optional. `repeat` (1 to 100000, default 1000) is how many times each lookup is repeated for timing. | `{ kdtree, brute, candidates, skipped, sameResult, speedup }`. Each of `kdtree` and `brute` holds `place`, `distanceMeters` and `lookupMicros`. |
| `POST /api/benchmark` | `{ queries, seed }` | `{ queries, kdTreeTotalMs, kdTreeAvgMicros, bruteTotalMs, bruteAvgMicros, speedup, mismatches }` |
| `POST /api/osm` | `{ kind: "nominatim", q, limit, viewbox }` or `{ kind: "overpass", query }`. `limit` is 1 to 10. `viewbox` is `[west, north, east, south]` and is optional (it restricts the search to that box). | The raw OpenStreetMap JSON (`200`), or `{ error }` with `502` if the server could not reach OpenStreetMap, or `400` for a bad request. Needs `curl` on the server. See [The server's OpenStreetMap fallback](#the-servers-openstreetmap-fallback). |
| `POST /api/share` | `{ name, geojson }`: a name and the GeoJSON map to share (up to 30 MB). | `{ id }`. The map is kept in memory for 6 hours, and only the 10 most recent are kept. |
| `POST /api/shared` | `{ id }` | The `{ name, geojson }` that was shared, or `404` with `{ error }` if the ID is unknown or has expired. |

---

## Glossary

| Term | Meaning |
|---|---|
| **GeoJSON** | A text file format for map data. Roads and footpaths are `LineString`s, places are `Point`s, areas are `Polygon`s. |
| **Overture Maps** | A free, open map dataset that our sample road and place data comes from. |
| **OpenStreetMap (OSM)** | A free map of the world edited by volunteers. The page can download its roads and footpaths for a place you search. |
| **Overpass API** | A free service that returns OpenStreetMap data for a chosen area. The page uses it when you load a place by name. |
| **Nominatim** | OpenStreetMap's place-name search. It turns a name like "Providence College" into a location. |
| **Graph / node / edge** | A network. Nodes are points (intersections or bends in a road or path); edges are the pieces joining them. |
| **Nearest place** | The closest named place to a point, such as the nearest hospital, found with the k-d tree and checked against brute force. |
| **Snapping** | Moving the spot you clicked to the nearest point on the road network. |
| **k-d tree** | A data structure that splits points into regions so the nearest one can be found without checking all of them. |
| **Brute force** | Checking every possibility one by one. Simple, but slow on large data. |
| **Haversine distance** | The distance between two latitude/longitude points over the Earth's surface. |
| **Benchmark** | A timing test: run the same work many times and measure how long it takes. |
| **Session** | One browser tab's own copy of the loaded map on the server, found by a random ID the page sends. It keeps visitors' maps separate. |
| **Port forwarding / tunnel** | A way to give a program running on your computer an address on the internet, so a phone elsewhere can open it. |
| **QR code** | A square pattern a phone camera reads as a web address. Here it opens your server's page, and optionally the map you have loaded. |

---

## Credits and licenses

The map and data come from open projects.

- Road data: [OpenStreetMap](https://www.openstreetmap.org/copyright) contributors, through Overture Maps (the sample files) or directly through the Overpass API (maps loaded by place name). OpenStreetMap data is available under the [ODbL](https://opendatacommons.org/licenses/odbl/).
- Places: Overture Maps (from Meta), and OpenStreetMap for maps loaded by place name.
- Land-use boundary: Overture Maps.
- Map tiles: [OpenFreeMap](https://openfreemap.org/), © [OpenMapTiles](https://www.openmaptiles.org/), data from OpenStreetMap.
- Place search: [Nominatim](https://nominatim.openstreetmap.org/) (OpenStreetMap). Please keep requests to about one per second.
- Road download: the [Overpass API](https://overpass-api.de/). Please don't load areas in rapid succession.
- Libraries: Leaflet, MapLibre GL JS, the MapLibre GL Leaflet plugin, and Turf.js.
- QR codes: [qrcode-generator](https://github.com/kazuhikoarase/qrcode-generator) 2.0.4 by Kazuhiko Arase (MIT license), built into the page.