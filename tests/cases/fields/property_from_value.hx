class Main {
	static var x(default, set) = 1;
	static function set_x(v) {
		trace("set " + v);
		return x = v;
	}
	var list(default, set) = [];
	function set_list(v) {
		v.push("end");
		return list = v;
	}
	function new() {}
	static function main() {
		x = 5;
		var m = new Main();
		m.list = ["a"];
		trace(x, m.list);
	}
}
