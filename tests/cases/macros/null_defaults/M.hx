import haxe.macro.Context;

class M {
	public static macro function show(field:String) {
		for (f in Context.getLocalClass().get().statics.get())
			if (f.name == field)
				return macro $v{haxe.macro.TypedExprTools.toString(f.expr(), true)};
		return macro null;
	}
}
