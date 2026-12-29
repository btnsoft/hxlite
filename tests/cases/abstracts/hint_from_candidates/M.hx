import haxe.macro.Context;
import haxe.macro.Expr;

using haxe.macro.Tools;

class M {
	#if macro
	static var found:Array<String> = [];
	#end

	public static macro function note(e:Expr):Expr {
		found.push(~/Unknown<\d+>/g.replace(Context.typeof(e).toString(), "?"));
		return macro {};
	}

	public static macro function notes():Expr
		return macro $v{found.join("\n")};
}
