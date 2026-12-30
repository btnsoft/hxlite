<h1 align="center">
  <img src="logo.svg" alt="hxlite" width="320">
</h1>

hxlite is an embeddable Haxe compiler and virtual machine written in C17.
Run scripts from the command line with `hxl` or call Haxe functions from C with `libhxl`.
The standard library is built in. You don't need a separate Haxe installation.

## Build and run

You'll need a C17 compiler and CMake 3.21 or later.

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
build/hxl run tests/cli/Main.hx
```

The [example](tests/cli/Main.hx) prints `42`. To run the same script
with its [HXML file](tests/cli/hello.hxml), use `build/hxl tests/cli/hello.hxml`.

Uncaught exceptions show the source line and its callers. Use
`build/hxl run -D message.reporting=classic Main.hx` to include character ranges.

To check a project without calling `main`, run `build/hxl check tests/cli/editor.hxml`.
Only check projects you trust. Macros can read files and run commands during compilation.

## Embedding in C and C++

Copy [libhxl.c](dist/libhxl.c) and [libhxl.h](dist/libhxl.h) into your project.
Compile `libhxl.c` as C17 and include `libhxl.h` directly in C or C++.
If you use CMake, you can also add hxlite with `add_subdirectory(hxlite)` and
link against `hxlite::hxl`.

The [example program](tests/api/embed.c) calls this Haxe function from C.

```haxe
class Main {
    static function area(w:Float, h:Float):Float {
        return w * h;
    }
}
```

After `hxl_compile` loads the script, `hxl_call` looks up the function by name.

```c
HxlValue sides[] = {hxl_float(5), hxl_float(2.5)};
HxlValue result;
if (hxl_call(vm, "Main.area", 2, sides, &result)) {
    printf("area: %.2f\n", result.as.f64);
} else {
    fprintf(stderr, "%s\n", hxl_error(vm));
}
```

Run the full example from the repository root. The first line should read `area: 12.50`.

```sh
mkdir -p build
cc -std=c17 -Idist tests/api/embed.c dist/libhxl.c -pthread -lm -o build/embed
build/embed
```

The [game loop example](tests/api/game.c) uses `hxl_reload` to change the
rules mid-game without resetting the player's position.

New VMs allow file access, environment access, shell commands, changing the
working directory and reading standard input. Call `hxl_permissions(vm, 0)`
before compiling to disable these operations for both scripts and macros.
For read-only file access, pass `HXL_FILE_READ` instead. The [header](include/libhxl.h)
lists the flags. Host callbacks and program output remain available.
These controls do not provide process isolation.

## Compatibility

hxlite aims to match Haxe 4.3.7 `--interp` and only targets its own VM.
When an HXML project specifies no target, `hxl check` uses Haxe's `cross` platform.
Macros can inspect the typed program and generate code. To use the Haxe standard
library in this mode, set `HAXE_STD_PATH` to its `std` directory.

`eval.NativeString` uses byte indexes. `eval.luv` support is limited to clocks,
results, error messages and basic loop operations. Thread loops use the VM's
scheduler. Standalone loops have no I/O or timer handles.

`sys.io.Process` supports pipes on Linux, macOS and Windows with `HXL_COMMAND`.
Pass an argument array to run a program directly. Omitting it runs a shell command.
Close stdin after writing and drain output before waiting for large commands.
Detached processes, nonblocking `exitCode(false)` and `sys.net.Socket` are unsupported.
Error messages, source positions and some macro details may also differ.

[CI](https://github.com/btnsoft/hxlite/actions/workflows/ci.yml) builds an iOS XCFramework and Android static
libraries for arm64 and x86_64. These use `HXL_NO_OS`, which disables OS extensions
including subprocesses.

## Tests

Run `ctest --test-dir build --output-on-failure` after building.
The [test suite](tests/README.md) runs offline.

## License

hxlite is released under the [MIT License](LICENSE).
Parts of `src/std` come from the Haxe standard library, which is also MIT licensed.
