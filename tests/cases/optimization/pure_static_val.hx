class Main { @:pure static function test() { trace(1); return 1; } static function main() { test(); var x = test(); var y = test(); trace(y); } }
