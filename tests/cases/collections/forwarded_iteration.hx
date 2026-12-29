@:forward abstract Obj(Dynamic) from Dynamic to Dynamic {
	public function iterator():Iterator<String> { var k = Reflect.fields(this); k.sort(Reflect.compare); return k.iterator(); }
}
@:forward abstract Range(Array<Int>) from Array<Int> {}
abstract Seq(Int) { public function new(n) this = n; public var length(get, never):Int; function get_length() return this; @:arrayAccess function at(i:Int):Int return i * i; }
class Main {
	static function main() {
		var o:Obj = {foo: 1, bar: 2};
		for (k in o) trace(k);
		var r:Range = [3, 4];
		for (x in r) trace(x);
		for (x in new Seq(4)) trace(x);
		trace([for (k in o) k + "!"]);
	}
}
