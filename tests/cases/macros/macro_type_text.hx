import haxe.macro.Expr;
class M {
	public static macro function text(e:Expr):Expr {
		var t = haxe.macro.Context.typeof(e), out = [];
		out.push(haxe.macro.TypeTools.toString(t));
		out.push(haxe.macro.TypeTools.toString(haxe.macro.Context.follow(t)));
		out.push(haxe.macro.ComplexTypeTools.toString(haxe.macro.Context.toComplexType(t)));
		return macro $v{out};
	}
	public static macro function printed():Expr {
		var c = macro class Foo<T:(A & B)> { function f(@:m a:Int, ?b:String) {} };
		return macro $v{new haxe.macro.Printer().printTypeDefinition(c)};
	}
	public static macro function lost():Expr {
		var s:String = null;
		try { s.length; return macro "read"; } catch (e:Dynamic) return macro "failed";
	}
}
private class P { public function new() {} }
enum Color { Red; }
class Main {
	static function main() {
		trace(M.text(Main));
		trace(M.text(Color));
		trace(M.text(new P()));
		trace(M.text([new P()]));
		trace(M.printed());
		trace(M.lost());
	}
}
