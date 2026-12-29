class Main { @:pure static function a() { trace("a"); return 1; } @:pure(true) static function b() { trace("b"); return 1; } @:pure(false) static function c() { trace("c"); return 1; }
static function main() { a(); b(); c(); var x = a(); trace(b() + 1); a() + b(); [a(), b()]; } }
