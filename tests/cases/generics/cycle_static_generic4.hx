@:generic class G<A> { public function new() {} public function f(a:A) { static var c = new Array<A>(); c.push(a); return c; } }
class Main { static function main() { trace(new G<Int>().f(1)); trace(new G<String>().f("a")); trace(new G<Int>().f(2)); } }
