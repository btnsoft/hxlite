abstract A(Int) from Int to Int { @:op(A++) inline function b():A { this += 16; return this; } }
class H {
	public var b(default, set):A = 2;
	public var plain:A = 2;
	public var fixed(default, null):A = 2;
	function set_b(v) { trace("set"); return b = v; }
	public function new() {}
}
class Main {
	static var n = 0;
	static var _p:A = 1;
	static var p(get, set):A;
	static function get_p() { n++; return _p; }
	static function set_p(v) { n += 10; return _p = v; }
	static function main() {
		var o = new H();
		o.b++;
		o.plain++;
		p++;
		var m = ["a" => (1:A)];
		m["a"]++;
		trace((o.b:Int), (o.plain:Int), (_p:Int), n, (m["a"]:Int));
	}
}
