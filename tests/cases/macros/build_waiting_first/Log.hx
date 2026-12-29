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

	/** Typing code builds the classes that still wait, but not a child of this one. */
	public static macro function typing():Array<Field> {
		text += "{ ";
		Context.typeof(macro 1);
		text += "} ";
		return null;
	}
}
