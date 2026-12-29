import haxe.macro.Context;
class Main {
	static macro function hook() {
		Context.onGenerate(types -> {
			var names = [for (t in types) haxe.macro.TypeTools.toString(t)];
			names = names.filter(s -> ~/^(a|z|Main|_Main)(\.|$)/.match(s));
			Context.addResource("order", haxe.io.Bytes.ofString(names.join(" ")));
		});
		return macro null;
	}
	static function main() {
		hook();
		trace(new z.Late().v, a.First.x, a.b.Deep.make(), z.Late.Color.Red);
		var t:T = {a: 1};
		trace(t.a, new Local());
		for (s in haxe.Resource.getString("order").split(" ")) trace(s);
	}
}
typedef T = {a:Int}
enum E { P; Q; }
class Local extends Base { public function new() super(); public function toString() return "local"; }
class Base { static var q = a.First.x; public function new() {} }
abstract Ab(Int) from Int { public function twice() return this * 2; }
function free() return 1;
