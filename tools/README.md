# Developer tools

You only need these tools to work on hxlite itself. Building `hxl` and `libhxl` takes
just CMake and a C compiler.

The tools are written in Haxe. On macOS, this command installs the right version in
`build/reference/`.

```sh
cmake -P tests/compare/Setup.cmake
```

Run a tool from the repository root. Without a command, it lists all of them.

```sh
export HAXE_STD_PATH="$PWD/build/reference/osx/std"
build/reference/osx/haxe --run tools.Main <command>
```

| Command | What it does |
| --- | --- |
| `amalgamate` | Rebuilds [dist](../dist/) from the sources. Run it after changing `src/` or `include/`. With `--check`, it only reports whether the files are up to date. |
| `dist_test` | Builds the C examples and tests against the files in `dist` |
| `check_c17` | Checks that the public header is valid C17 |
| `verify all` | Does a clean build, runs CTest and checks the upstream suites against Haxe |
| `extra --hxl build/hxl` | Compares [cases](../tests/cases/) linked to upstream sources. Add `--case NAME` for a single one. |
| `edges` | Compares the cases labeled `edge` with Haxe. The report in `build/reports/edges.tsv` separates [intentional differences](../tests/README.md#optional-checks). Use `--case NAME` for a single case in `edges-filtered.tsv`. |
| `bench` | Compares the speed of hxlite and Haxe |
| `gen_unicode` | Generates the Unicode tables in `src/unicode.c` |
| `haxe437_sha` | Creates optional `Sha224` and `Sha256` classes that give the same results as Haxe 4.3.7. To use them, add `-cp build/haxe437-sha` to your HXML file. |

`bash tools/verify.sh all` is a shortcut for `verify all`.

For the embedding benchmark, build one or more copies of
[measure.c](../tests/bench/embedding/measure.c) and pass their paths to the runner.
It checks each result, saves the samples and prints the median for each engine.

```sh
cc -std=c17 -O2 -Iinclude tests/bench/embedding/measure.c build/libhxl.a -lm -o build/hxlbench
build/reference/osx/haxe --run tests.bench.embedding.Compare --csv build/bench.csv build/hxlbench
```
