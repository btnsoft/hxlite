Keep the root README short and in plain English, with working examples and links to detailed documentation.

Every bug fix must include a standalone regression test. Reproduce the bug with
the smallest input you can, confirm the test fails before the fix and passes
after it, and make it runnable by name with CTest, offline and without Haxe or
Python. See tests/README.md for examples.
