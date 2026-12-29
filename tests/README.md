# Tests

[Build hxlite](../README.md#build-and-run), then run CTest from the repository root.
The default suite works offline without Haxe or Python.

```sh
ctest --test-dir build -j 4 --output-on-failure
ctest --test-dir build -L patterns --no-tests=error --output-on-failure
ctest --test-dir build -R '^hx\.collections\.array_stale$' --no-tests=error --output-on-failure
```

| Directory | What belongs here | CTest label |
| --- | --- | --- |
| [cases](cases/) | Language and standard library programs, grouped by topic | `language` or a topic name |
| [api](api/) | Public C API tests and host programs, plus a C++ client when available | `api` |
| [native](native/) | Compiler, VM, GC and memory checks | `native` |
| [cli](cli/) | Command line, HXML, diagnostics and streams | `cli` or a suite name |
| [bench](bench/) | Optional benchmarks | |
| [compare](compare/) | Optional comparisons with Haxe 4.3.7 | |

## Fixing a bug

**Every bug fix comes with a standalone regression test.** Start with the smallest
program that reproduces the bug. Run the test by name, confirm it fails, apply
the fix and run it again. Then run the full suite.

For a language or library bug, add `<name>.hx` to the relevant topic and use
the same name in its `cases.json`. A local test only needs an expected result.

```json
{
  "resize_after_shift": {"stdout": "[7,null,null]\n"},
  "invalid_assignment": {"error": {"line": 4, "code": "TYPE_MISMATCH"}}
}
```

CTest copies each program to a fresh directory as `Main.hx`. Put extra modules
under `<name>/`, as in [module](cases/basics/module/). Outputs include the final
newline. Use `"output": "<name>.out"` for long or binary output. A runtime
exception can specify `stdout`, `stderr` and `exit`. Only tests tied to an
upstream source need `source` and `line`.

For a CLI bug, add a named case to a suite such as [hxml.json](cli/hxml.json).
A case inherits the suite's files and arguments. The defaults are `build.hxml`,
exit code zero and empty output on both streams. For a C host or VM bug, register
a separate executable in [CMakeLists.txt](CMakeLists.txt).

Run `cmake --build build` after adding a test. Use `--no-tests=error` with
a filter so a misspelled name fails.

## Optional checks

CI runs the full suite with AddressSanitizer, LeakSanitizer and UndefinedBehaviorSanitizer
on Linux. To reproduce the run with Clang installed, use a separate build directory.

```sh
cmake -S . -B build-sanitize -DCMAKE_BUILD_TYPE=RelWithDebInfo \
  -DCMAKE_C_COMPILER=clang -DHXL_CXX="$(command -v clang++)" -DHXL_SANITIZE=ON
cmake --build build-sanitize --parallel 4
ASAN_OPTIONS=detect_leaks=1:halt_on_error=1 UBSAN_OPTIONS=print_stacktrace=1:halt_on_error=1 \
  ctest --test-dir build-sanitize --parallel 4 --no-tests=error --output-on-failure
```

- `ctest --test-dir build -L edge` runs the edge cases against the local expectations.
  The [edges command](../tools/README.md) runs the same programs with both interpreters
  and reports matches, intentional differences and other differences separately
  in `build/reports/edges.tsv`.
- `ctest --test-dir build -L intentional --no-tests=error` checks the local results
  for [array growth after shift](https://github.com/HaxeFoundation/haxe/issues/13300),
  [SHA-224 byte input](https://github.com/HaxeFoundation/haxe/issues/13301),
  [UTF-8 string hashing](https://github.com/HaxeFoundation/haxe/pull/7009#issuecomment-396563030),
  [equivalent compressed streams](cases/system/zip_read_compatible_streams.hx)
  and source locations in `Path`, `Template` and `Vector`.
- On macOS, `bash tests/native/guard.sh` runs memory checks with Guard Malloc.
- For performance measurements, see [developer tools](../tools/README.md).

An intentional difference in `cases.json` records a `reason` and the expected
Haxe output. Use `haxe_stdout` for successful runs and `haxe_stderr` for errors.
The comparison checks both exit codes and both output streams. For Haxe diagnostics
it strips only the standard library installation path. The message, source lines
and callers must match each interpreter's recorded output. A changed local result
is a regression.
