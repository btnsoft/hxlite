#if macro
import haxe.macro.Context;
#end

class Hidden {
	static var a:Int = 1;
	public static function f(a:Int) return a;
}

class Main {
	static function any(v:Dynamic) {}
	static function none() {}
	static function same<T>(v:T) {}

	macro static function why(e) {
		var text = try {
			Context.typeof(e);
			"fine";
		} catch (e:haxe.macro.Expr.Error) e.message;
		return macro $v{text};
	}

	static function main() {
		var s = "x";
		Sys.println(why(Hidden.f(Hidden.a)));
		Sys.println(why(any(s.nope)));
		Sys.println(why(any(Hidden.nope)));
		Sys.println(why(any(Hidden.f())));
		Sys.println(why(any(Hidden.f(1, 2))));
		Sys.println(why(any(Hidden.f("a"))));
		Sys.println(why(same(none())));
		Sys.println(why(any(zz)));
		Sys.println(why(any(() -> zz)));
		Sys.println(why(any({zz; 1;})));
		Sys.println(why(any(throw zz)));
		Sys.println(why(any(break)));
		Sys.println(why(any(1 + none())));
		Sys.println(why(any(Nope)));
		Sys.println(why(any(new Nope())));
		Sys.println(why(any(Hidden.f(1) = 2)));
		Sys.println(why(any(switch s { case Z: 1; case _: 2; })));
	}
}
