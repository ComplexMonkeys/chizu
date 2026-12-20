CXXFLAGS = -std=c++26 -Os -s -Wall -Wextra
GITHUB = https://raw.githubusercontent.com
CURL = curl -fsSL --create-dirs --parallel

chizu: chizu.cpp map.hpp map.bin
	$(CXX) $(CXXFLAGS) -o $@ $< -lz

# only needed when the map itself changes
map: bake
	./bake

bake: bake.cpp map.hpp
	$(CXX) $(CXXFLAGS) -O2 -o $@ $< -lz -lpng

raw:
	$(CURL) -o 'raw/#1.json' '$(GITHUB)/smartnews-smri/japan-topography/main/data/municipality/geojson/s0010/N03-21_[01-47]_210101.json'
	$(CURL) -o 'raw/#1-#2.png' 'https://s3.amazonaws.com/elevation-tiles-prod/terrarium/7/[107-116]/[45-55].png'
	$(CURL) -o raw/lakes.geojson $(GITHUB)/nvkelso/natural-earth-vector/master/geojson/ne_10m_lakes.geojson
	$(CURL) -o raw/JP.zip https://download.geonames.org/export/dump/JP.zip
	unzip -o raw/JP.zip JP.txt -d raw

.PHONY: map
