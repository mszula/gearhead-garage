Gearhead Garage @VERSION@ (a web browser)
==============================================

A reimplementation of the engine of Gearhead Garage (1999), the virtual car-repair game, for a web
browser. This folder is the page and the engine, to put on a web server; the game's data is not
included. The page fetches it from data1.cab of the original CD, unchanged, in the pieces the game
reads, as data1.manifest tells (made from that cabinet with tools/web_manifest.py of the source).

Putting it on a server
----------------------
1. Copy this folder's files to the web server (any static host).
2. Put data1.cab and data1.manifest where the page looks for them: @DATAURL@ (relative to the page,
   or a whole URL; tools/package.sh takes another one in GHG_WEB_DATA_URL). data1.cab is 28 MB:
   some static hosts take no file that big (Cloudflare Pages: 25 MB); an object store (Cloudflare
   R2, S3) or a VPS does.
3. The server must:
   - answer range requests for data1.cab (Accept-Ranges: bytes, 206 Partial Content), and send it
     without Content-Encoding (it is compressed already);
   - send gearhead-garage.wasm as application/wasm (gzip or brotli are welcome there);
   - for data on another origin than the page: allow it with CORS (Access-Control-Allow-Origin,
     the Range request header); see r2-cors.json;
   - cache data1.cab for good (Cache-Control: public, max-age=31536000, immutable) and the rest
     with revalidation (Cache-Control: no-cache), so a new version reaches the players at once.
   nginx.conf has these for nginx. The page needs https (or localhost): its service worker,
   IndexedDB and the hash checks need a secure context.

What the players get
--------------------
The game starts at once and fetches what it reads (about 6 MB to the sign-in screen), the rest in
the background; the browser keeps it (IndexedDB), so a later visit fetches nothing and the game
plays offline. The saves and the settings stay in the browser too; the start screen exports them
(a zip of the PC version's files) and imports them. Mouse and keyboard as in the original; F10 or
Esc opens the pause menu, Alt+Enter full screen.

Source and licence: https://github.com/mszula/gearhead-garage (GPL-3.0-or-later, see LICENSE).
SDL2 (zlib licence) by the SDL project, https://libsdl.org; Emscripten (MIT), https://emscripten.org.
