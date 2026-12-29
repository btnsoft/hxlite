class Main {
	static function dy(v:Dynamic):Dynamic return v;
	static function one(a:Int) return a;
	static function t(f:Void->Dynamic) {
		try trace(f()) catch (e:Dynamic) trace("error", Std.string(e));
	}
	static function main() {
		t(() -> dy([1]).copy(1));
		t(() -> dy([1]).push(1, 2, 3));
		t(() -> dy("abc").charAt(1, 2));
		t(() -> dy("abc").toUpperCase(1));
		t(() -> dy([1 => 2]).get(1, 2));
		t(() -> dy(Std.int)(1, 2));
		t(() -> dy(Math.sqrt)(4, 5));
		t(() -> dy(Type.typeof)(1, 2));
		t(() -> dy(one)(1, 2));
	}
}
