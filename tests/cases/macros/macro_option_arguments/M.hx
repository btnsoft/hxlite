import haxe.extern.EitherType;
import haxe.macro.Expr;

class M {
	#if macro
	static var all:Array<String> = [];

	public static function note(text:String, d:Dynamic, ?a:Any, ?e:EitherType<String, Expr>, ?list:Array<Dynamic>)
		all.push([text, d, a, e, list].map(Std.string).join(" "));
	#end

	public static macro function seen()
		return macro $v{all.join("\n")};
}
