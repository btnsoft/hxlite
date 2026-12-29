class C {
	public static function f(a:Int):Int return a * 2;
	public static inline function g(a:Int):Int return a * 2;
	public static dynamic function h(a:Int):Int return a * 2;
	public static function self(a:Int) return f(a) + 1;
	public static function rec(n:Int):Int return n == 0 ? 0 : 1 + rec(n - 1);
	public static function o(?a:Int, b:Int = 4):Int return b;
	public function new() {}
	public function m() return 1;
	static public function go() return new C().m();
}
class Main {
	static function loc(a:Int) return a;
	static function t(s:String, f:Void->Dynamic) try trace(s, f()) catch (e:Dynamic) trace(s, "EXC " + e);
	static function main() {
		var before = C.f;
		t("0", () -> C.f == before);
		for (n in ["f", "g", "h", "rec", "o"]) t("set " + n, () -> { Reflect.setField(C, n, function(a:Int) return -a); "ok"; });
		t("f", () -> C.f(10)); t("before", () -> before(10)); t("closure", () -> { var q = C.f; q(10); }); t("self", () -> C.self(10));
		t("eq", () -> C.f == before);
		t("g", () -> C.g(10)); t("h", () -> C.h(10)); t("rec", () -> C.rec(3));
		t("refl", () -> Reflect.callMethod(C, Reflect.field(C, "f"), [4]));
		t("dyn", () -> (C : Dynamic).f(6));
		Reflect.setField(Main, "loc", function(a:Int) return a + 100); t("loc", () -> loc(1)); t("map", () -> [1, 2].map(loc));
		t("inst", () -> { Reflect.setField(new C(), "m", () -> 5); 1; }); t("proto", () -> { Reflect.setField(C, "m", () -> 5); C.go(); });
		t("null", () -> { Reflect.setField(C, "f", null); C.f(1); });
		t("std", () -> { Reflect.setField(Std, "string", x -> "S"); Std.string(3); });
		t("std2", () -> { Reflect.setField(StringTools, "trim", x -> "T"); StringTools.trim(" a "); });
		t("std3", () -> { Reflect.setField(Math, "abs", x -> 9); Math.abs(-1); });
		t("int", () -> { Reflect.setField(C, "f", 5); C.f(1); });
		t("fields", () -> Type.getClassFields(C).join(","));
		t("new", () -> { Reflect.setField(C, "zzz", 5); Reflect.field(C, "zzz"); });
	}
}
