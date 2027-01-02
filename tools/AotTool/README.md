# AotTool

Translates PS2 code to native code ahead of time, for systems where an app can't generate code
while it's running (ie.: iOS without JIT).

An emulator built with `-DCODEGEN_USE_INTERPRETER=ON -DUSE_AOT_LIBRARY=ON` never creates executable
memory. Every block is first looked up in `PlayBlocks.dylib`, which is part of the app. Blocks that
are not in there still work, but are executed by a slower interpreter and are added to `MissingBlocks.bin`
in the app's documents, which can be given to this tool to make a more complete library.

The library contains code that comes from the game, it's made by the person that owns the game and is not
meant to be distributed.

## Building

    cmake -G Ninja -S tools/AotTool -B build-aot -DCMAKE_BUILD_TYPE=Release -DENABLE_AMAZON_S3=OFF
    ninja -C build-aot AotTool

The `patches/CodeGen.patch` file needs to be applied on `deps/CodeGen` before doing that.

## Making a library

    # Finds code inside of the game's executable
    AotTool scan main.elf game.blocks arcadedefs/akaievo*.arcadedef

    # Does the same for IOP modules, as they are in memory once loaded (file names are their addresses)
    AotTool scan-iop iop.blocks 00021600.bin ...

    # Translates and adds the library to the app, more block files can be specified
    tools/AotTool/make_library.sh -i Play.ipa AotTool output game.blocks iop.blocks MissingBlocks.bin

`output/Play_with_blocks.ipa` can then be signed and installed (ie.: with Sideloadly).

The library needs to be made again if the emulator changes in a way that affects generated code, the app will
refuse to use it if that's the case. `LIBRARY_VERSION` in `Source/AotLibrary.h` must be updated for changes
that can't be detected.

## Checking a library

    tools/AotTool/make_library.sh -t macos AotTool output-mac game.blocks
    AotTool verify output-mac/PlayBlocks.dylib 2000 game.blocks

This executes blocks with random data using both the library and the interpreter, and compares results.
