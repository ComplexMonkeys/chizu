# chizu

*Chizu* (地図, Japanese for "map") draws a pixel map of Japan that lights up the prefectures you have visited.

## Usage

Needs a C++26 compiler with `#embed` (GCC 15+ or Clang 19+) and zlib.

```sh
make
./chizu places.txt map.png          # all of japan
./chizu places.txt map.png sapporo  # zoomed in on a town
```

## Browser version

Needs [Emscripten](https://emscripten.org/) too. This makes a static page in `dist/`:

```sh
make web PLACES=places.txt
python3 -m http.server -d dist  # http://localhost:8000
```

- click, scroll or pinch to zoom, drag to move around
- click a town in the list to jump to it, point at a pin to see its name
- keys: `+`, `-`, arrows, and `0` or `esc` for all of Japan

The page includes your list of towns, but not the comments.

## Your places

Create a text file with the towns you have visited, one name per line, newest last:

```
# lines can have comments
Sapporo
Fuchu, Hiroshima
Naha
```

Pass its path as the first argument. The file can have any name and be in any folder, for example `./chizu ~/travel/japan.txt map.png`. Run the command again after adding a town to update the map.

Names are in English letters. Upper or lower case, spaces and hyphens don't matter. An unknown name stops the program with an error.

When several towns share a name, the largest one is used and the program lists the others. Add the prefecture to pick one, as in `Fuchu, Hiroshima`. If that still isn't enough, add the type of town too, as in `Fuchu-shi, Hiroshima`.

## Map data

`map.bin` is built into the program. To recreate it, run `make raw` to download the sources and `make map` to pack them (needs libpng, curl and unzip):

- municipality borders: [smartnews-smri/japan-topography](https://github.com/smartnews-smri/japan-topography), based on MLIT National Land Numerical Information (N03, 2021)
- elevation: [Terrain Tiles](https://registry.opendata.aws/terrain-tiles/) on AWS
- towns: [GeoNames](https://www.geonames.org/), CC BY 4.0
- lakes: [MLIT National Land Numerical Information](https://nlftp.mlit.go.jp/ksj/gml/datalist/KsjTmplt-W09-v2_2.html) (W09, 2005)

## License

GPL-3.0. `font.woff2` is [JetBrains Mono](https://github.com/JetBrains/JetBrainsMono), OFL-1.1. The map data keeps the terms of its sources above.
