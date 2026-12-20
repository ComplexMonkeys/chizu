CXXFLAGS = -std=c++26 -Os -s -Wall -Wextra
GITHUB = https://raw.githubusercontent.com
CURL = curl -fsSL --create-dirs --parallel

chizu: chizu.cpp chizu.hpp map.hpp map.bin
	$(CXX) $(CXXFLAGS) -o $@ $< -lz

# browser version, comments in the places file stay private
PLACES = places.txt
web: chizu dist/chizu.js
	./chizu $(PLACES) dist/map.png
	sed 's/[[:space:]]*#.*//; /^[[:space:]]*$$/d' $(PLACES) > dist/places.txt
	cp index.html font.woff2 dist/

dist/chizu.js: web.cpp chizu.hpp map.hpp map.bin
	mkdir -p dist
	em++ -std=c++26 -Os -Wall -Wextra -Wno-c23-extensions -fwasm-exceptions -sUSE_ZLIB=1 -sEXPORT_ES6 -sENVIRONMENT=web \
		-sFILESYSTEM=0 -sINITIAL_MEMORY=16MB -sEXPORTED_RUNTIME_METHODS=ccall,HEAPU8 -o $@ web.cpp

# only needed when the map itself changes
map: bake
	./bake

bake: bake.cpp map.hpp
	$(CXX) $(CXXFLAGS) -O2 -o $@ $< -lz -lpng

raw:
	$(CURL) -o 'raw/#1.json' '$(GITHUB)/smartnews-smri/japan-topography/main/data/municipality/geojson/s0010/N03-21_[01-47]_210101.json'
	$(CURL) -o 'raw/#1-#2.png' 'https://s3.amazonaws.com/elevation-tiles-prod/terrarium/9/[428-467]/[180-223].png'
	$(CURL) -o raw/lakes.zip https://nlftp.mlit.go.jp/ksj/gml/data/W09/W09-05/W09-05_GML.zip
	unzip -o raw/lakes.zip W09-05-g_Lake.shp -d raw
	$(CURL) -o raw/JP.zip https://download.geonames.org/export/dump/JP.zip
	unzip -o raw/JP.zip JP.txt -d raw

.PHONY: web map raw
