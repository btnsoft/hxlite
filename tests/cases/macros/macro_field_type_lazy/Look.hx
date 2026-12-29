import haxe.macro.Context;
import haxe.macro.Expr;
import haxe.macro.TypeTools;

class Look {
	static var text = "";

	/** Code is not typed while classes are being built, so its types come as TLazy. */
	public static macro function kinds():Array<Field> {
		for (f in TypeTools.getClass(Context.getType("Main.Fields")).fields.get())
			text += f.name + ":" + (f.type.match(TLazy(_)) ? "lazy " : "") + TypeTools.toString(f.type) + "; ";
		return null;
	}

	public static macro function show()
		return macro $v{text};
}
