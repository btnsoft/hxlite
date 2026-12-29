import haxe.macro.Expr;

class Order {
	static var names:Array<String> = [];

	public static macro function step(name:String):Expr {
		names.push(name);
		return macro 1;
	}

	public static macro function list():Expr
		return macro $v{names.join(", ")};
}
