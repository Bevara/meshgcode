# meshgcode
This filter reads the paths of 3D printers and milling machines (G-code) and passes them on to mesh3d, which draws them as a picture or as an interactive scene.

Name both filters: `with="meshgcode_1;mesh3d_1"`. This one reads the file and gives the model as it is
in memory, without a file format between them; see [mesh3d](https://github.com/Bevara/mesh3d)
for how it is drawn.

What a printer lays down is drawn as threads of its width and height, in the colours that slicers give
to walls, floors, infill and supports. Without any plastic, the file is for a milling machine, a
laser or a plotter: its working moves are drawn as wires.

| Read | Not read |
|---|---|
| G0 to G3 with I, J or R, in absolute or relative places, millimetres or inches; G28, G92, M82, M83; the comments of Cura, PrusaSlicer, OrcaSlicer and Bambu Studio on the kind, width and height of what follows | arcs in the planes of G18 and G19 (drawn straight), G5 curves, drilling cycles, the loops and variables of LinuxCNC, macros, binary G-code (`.bgcode`) |

What the printer does before the object (a line to start the flow) is left out when the file says so.
Above a million segments, threads are made simpler, by 0.05 to 0.2 mm.

## Requirements

[CMake](https://cmake.org/) is used as a build system. To install it, follow
[Debian build instructions](developing_in_debian.md).

[Emscripten SDK](https://emscripten.org/) is required for building
WebAssembly artifacts. To install it, follow the
[Download and Install](https://emscripten.org/docs/getting_started/downloads.html)
guide:

```bash
cd $OPT

# Get the emsdk repo.
git clone https://github.com/emscripten-core/emsdk.git

# Enter that directory.
cd emsdk

# Download and install the latest SDK tools.
./emsdk install latest

# Make the "latest" SDK "active" for the current user. (writes ~/.emscripten file)
./emsdk activate latest
```

## Building the accessor

```bash
# Setup EMSDK and other environment variables. In practice EMSDK is set to be
# $OPT/emsdk.
source $OPT/emsdk/emsdk_env.sh

# Assuming you are in the root level of the cloned repo :
emcmake cmake .
emmake make
```

Once built, you can use and distribute meshgcode_1.wasm with your universal tags.

## Documentation

For more details, please visit our documentation at https://bevara.com/documentation/develop/.
