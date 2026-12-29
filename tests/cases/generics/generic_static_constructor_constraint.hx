class S { public function new(s:String) trace(s); }
class Main { @:generic static function g<A:haxe.Constraints.Constructible<String->Void>>(a:A) { static var c = new A("foo"); trace(c); }
static function main() { g(new S("a")); } }
