# chizu

*Chizu* (地図, Japanese for "map") is a pixel map of Japan that lights up where you have been. It runs in the browser or saves the map as a png.

[![Pixel map of Japan with the visited prefectures in green](https://verkko.dev/chizu/map.png)](https://verkko.dev/chizu/)

Try it at [verkko.dev/chizu](https://verkko.dev/chizu/).

## Usage

Needs a C++26 compiler with `#embed` (GCC 15+ or Clang 19+) and zlib.

```sh
make
./chizu places.txt map.png          # all of japan
./chizu places.txt map.png sapporo  # zoomed in on a place
```

## Browser version

Needs [Emscripten](https://emscripten.org/) too. This makes a static page in `dist/`:

```sh
make web PLACES=places.txt
python3 -m http.server -d dist  # http://localhost:8000
```

- **zoom:** click, scroll or pinch, or use the buttons
- **move:** drag the map once you have zoomed in
- **names:** point at a dot or pin, on a phone tap it
- **places visited:** click one to go there, click Tokyo to show or hide its wards
- **prefecture squares:** point at one to see its name and find it on the map
- **keys:** `+`, `-`, arrows, and `0` or `esc` for all of Japan

The closest zoom has the borders of every city, town and village, and the ones you have visited stand out. On phones the list and buttons are below the map.

The page includes your list of places, but not the comments.

## Your places

Create a text file with the places you have visited, one name per line, newest last:

```
# lines can have comments
Sapporo
Fuchu, Hiroshima
Tokyo
Shibuya
Naha
```

Pass its path as the first argument. The file can have any name and be in any folder, for example `./chizu ~/travel/japan.txt map.png`. Run the command again after adding a place to update the map.

- **Spelling:** use English letters. Upper or lower case, spaces and hyphens don't matter. An unknown name stops the program with an error.
- **Shared names:** the largest place is used and the program lists the others. Add the prefecture to pick one, as in `Fuchu, Hiroshima`. If that still isn't enough, add the type too, as in `Fuchu-shi, Hiroshima`.
- **Tokyo:** `Tokyo` unlocks the prefecture. To light up the wards you have been to, add them by name, like `Shibuya` above.

## Map data

`map.bin` is built into the program. To recreate it, run `make raw` to download the sources and `make map` to pack them (needs libpng, curl and unzip):

- borders: [smartnews-smri/japan-topography](https://github.com/smartnews-smri/japan-topography), based on MLIT National Land Numerical Information (N03, 2021)
- lakes: [MLIT National Land Numerical Information](https://nlftp.mlit.go.jp/ksj/gml/datalist/KsjTmplt-W09-v2_2.html) (W09, 2005)
- elevation: [Terrain Tiles](https://registry.opendata.aws/terrain-tiles/) on AWS
- places: [GeoNames](https://www.geonames.org/), CC BY 4.0

## License

GPL-3.0. `font.woff2` is [JetBrains Mono](https://github.com/JetBrains/JetBrainsMono), OFL-1.1. The map data keeps the terms of its sources above.
