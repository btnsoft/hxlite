class Main {
	static function dy(v:Dynamic):Dynamic return v;
	static function t(f:Void->Dynamic) {
		try trace(f()) catch (e:Dynamic) trace("error", Std.string(e));
	}
	static function main() {
		var values:Array<Dynamic> = [null, true, 5, 1.5, "q", [1, 2], {a: 1}, Main, t];
		for (v in values) {
			t(() -> v[0]);
			t(() -> dy([1, 2]).join(v));
			t(() -> dy([1]).concat(v));
			t(() -> dy("abc").charAt(v));
			t(() -> dy("abc").split(v));
			t(() -> dy(Math).sqrt(v));
			t(() -> dy(Std).parseInt(v));
			t(() -> dy(Std).int(v));
			t(() -> dy(["k" => 1]).get(v));
			t(() -> Type.enumIndex(v));
			t(() -> Type.getClassName(v));
			t(() -> {
				var n = 0;
				for (x in (v : Array<Dynamic>)) n++;
				n;
			});
			t(() -> dy(v) && true);
			t(() -> dy(v) || false);
		}
	}
}
