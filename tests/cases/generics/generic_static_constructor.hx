class Main { @:generic static function g<A:haxe.Constraints.Constructible<String->Void>>(a:A) { static final c = new A("foo"); trace(c); }
static function main() { trace(1); } }
