class Main {
	var self:Main;
	function new(other:Main = this) self = other;
	function unused(other = this) {}
	function same(other:Main = this) return this == other;
	static function main() {
		var a = new Main();
		var b = new Main(a);
		trace(a.self == a, b.self == a);
		trace(a.same(), a.same(null), a.same(b), a.same(a));
		var bound = b.same;
		trace(bound(), bound(a));
	}
}
