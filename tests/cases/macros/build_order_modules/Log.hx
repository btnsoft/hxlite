import haxe.macro.Context;
import haxe.macro.Expr;

class Log {
	static var text = "";

	public static macro function seen():Array<Field> {
		text += Context.getLocalClass() + " ";
		return null;
	}

	public static macro function show()
		return macro $v{text};
}
