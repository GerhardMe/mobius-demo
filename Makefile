# Mobius demo Makefile (inside nix develop)
#
#   make                  the site in build/site/ (demo.js, .wasm, .data, index.html;
#                         demo-nojspi.*, the same for browsers without JSPI)
#   make serve            the site on http://localhost:8000/ (reloads itself on each build)
#   make MOBIUS=../mobius the same against a Mobius checkout beside this one
#   make cache            the scenes' objects laid out anew into cache/ (natively:
#                         $(MOBIUS)/mobius-check, built in that checkout's nix develop)
#
# Mobius (a submodule, mobius/) is built for the web by its own Makefile
# (libmobius-wasm.a); the demo is compiled with the same flags and linked
# with it, the demo's scenes (assets/) and their laid objects (cache/) packed in.

MOBIUS ?= mobius
SITE := build/site
EMXX := em++
PORT := --use-port=$(EMDAWNWEBGPU)/emdawnwebgpu.port.py
FLAGS := -std=c++17 -O2 -pthread -DMOBIUS_NO_GL -DMOBIUS_WEBGPU $(PORT) -Wall -Wextra
INCLUDES := -I$(MOBIUS)/src -I$(GC_WASM)/include -I$(PUGIXML_WASM)/include -I$(EIGEN_INCLUDE) -I$(GLM_INCLUDE)
# Two links of the same objects: demo.js with JSPI (waiting for the GPU hands
# the browser its turn: Chrome, Edge, Firefox), and demo-nojspi.js for the
# browsers without it (Safari, so every browser on iOS), where nothing may
# wait: the CPU's physics and WebGL2 (main.cpp asks which it is). Its memory
# capped at 1 GB (iOS will not reserve the default 2 GB of shared memory).
JSPI := -sJSPI -sJSPI_EXPORTS=demo_physics,demo_load,demo_delete
NOJSPI := -sMAXIMUM_MEMORY=1GB
LINK := -O2 -pthread -sPTHREAD_POOL_SIZE=navigator.hardwareConcurrency -sALLOW_MEMORY_GROWTH=1 -sSTACK_SIZE=4MB \
	-sEXPORTED_FUNCTIONS=_main,_demo_physics,_demo_load,_demo_toggle,_demo_camera,_demo_body_at,_demo_grab,_demo_aim,_demo_let_go,_demo_select,_demo_box,_demo_clear,_demo_delete,_demo_where,_demo_together -sEXPORTED_RUNTIME_METHODS=ccall,FS -sENVIRONMENT=web,worker -sMIN_WEBGL_VERSION=2 -sMAX_WEBGL_VERSION=2 $(PORT) -L$(GC_WASM)/lib -L$(PUGIXML_WASM)/lib -lgeometry-central -lpugixml
SRCS := $(wildcard src/*.cpp)
OBJS := $(SRCS:src/%.cpp=build/obj/%.o)
LIB := $(MOBIUS)/libmobius-wasm.a
# The scenes' laid objects, laid natively (make cache): laying wormhole's
# takes ~10 s natively and longer in the browser, so it is packed in and read.
SCENES := $(wildcard assets/scenes/*.json)
ASSETS := $(shell find assets -type f) $(wildcard cache/*.laid)

.PHONY: all serve clean mobius cache

WEB := $(wildcard web/*)

all: $(SITE)/demo.js $(SITE)/demo-nojspi.js $(WEB:web/%=$(SITE)/%)

mobius:
	$(MAKE) -s -C $(MOBIUS) libmobius-wasm.a

$(LIB): mobius

build/obj/%.o: src/%.cpp $(wildcard src/*.hpp) $(shell find $(MOBIUS)/src -name '*.hpp') $(LIB)
	@mkdir -p $(dir $@)
	$(EMXX) $(FLAGS) $(INCLUDES) -c $< -o $@

$(SITE)/demo.js $(SITE)/demo-nojspi.js: $(SITE)/%.js: $(OBJS) $(LIB) $(ASSETS) Makefile
	@mkdir -p $(SITE)
	$(EMXX) $(OBJS) $(LIB) -o $@ $(LINK) $(if $(findstring nojspi,$*),$(NOJSPI),$(JSPI)) \
		--preload-file assets@/assets --preload-file cache@/.cache
	date +%s%N > $(SITE)/version.txt

$(SITE)/%: web/%
	@mkdir -p $(SITE)
	cp $< $@
	date +%s%N > $(SITE)/version.txt

# Each scene run once by Mobius's check (natively), which lays its objects
# into .cache/ (or finds them there); kept in cache/.
cache:
	@mkdir -p cache .cache
	for s in $(SCENES); do $(MOBIUS)/mobius-check $$s /dev/null > /dev/null || exit 1; done
	cp .cache/*.laid cache/

serve: all
	node tools/serve.mjs $(SITE) 8000

clean:
	rm -rf build
