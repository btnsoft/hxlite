class Main { @:generic static function g<A>(a:A) { static var c = 0; c++; trace(c); }
static function main() { g(1); g(2); g("a"); } }
