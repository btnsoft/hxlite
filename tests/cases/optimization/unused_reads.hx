class Box { public var id:Int; public var f:Void->Int; public function new() {} public var g(get, never):Int; function get_g():Int { trace("getter"); return 1; } }
enum Wrap { One(x:Int); }
class Main {
	static function t(name:String, f:Void->Void) try { f(); trace(name + " ok"); } catch (e:Dynamic) trace(name + " " + e);
	static function main() {
		var b:Box = null, a:Array<Int> = null, n:Null<Int> = null;
		t("field", function() { b.id; });
		t("text", function() { '${b.id}'; });
		t("sum", function() { b.id + a[0]; });
		t("compare", function() { !(b.id == 1); });
		t("enum", function() { One(b.id); });
		t("coalesce", function() { n ?? b.id; });
		t("closure", function() { b.f; });
		t("getter", function() { new Box().g; });
		t("parts", function() { b.id + { trace("part"); 1; }; });
		t("array", function() { [b.id]; });
		t("object", function() { var z = 1; {x: b.id}; z = 2; });
		t("if", function() { if (b.id > 1) {} });
		t("var", function() { var u = b.id; });
		t("return", function() { return b.id; });
	}
}
