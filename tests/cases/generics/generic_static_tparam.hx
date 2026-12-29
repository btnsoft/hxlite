class Main { @:generic static function g<A>(a:A) { static var c:Array<A> = []; c.push(a); trace(c); }
static function main() { g(1); g(2); g("a"); } }
