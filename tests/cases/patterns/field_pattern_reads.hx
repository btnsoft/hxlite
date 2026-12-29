class P {
	public var x(get, never):Int;
	public var n:P;
	public function new() {}
	function get_x() { trace("get"); return 1; }
}
class Main {
	static function main() {
		trace(switch new P() { case {x: 2}: "2"; case {x: 1}: "1"; case _: ""; });
		trace(switch new P() { case {x: _}: "any"; });
		var none:P = null;
		trace(switch none { case {x: _}: "has"; case null: "null"; });
		try trace(switch new P() { case {n: {x: _}}: "has"; case _: "none"; }) catch (e) trace(e.message);
	}
}
