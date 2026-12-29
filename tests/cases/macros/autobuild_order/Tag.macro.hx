import haxe.macro.Context;

class Tag {
	static function add(tag:String) {
		var fields = Context.getBuildFields();
		if (Context.getLocalClass().get().isInterface) return null;
		for (f in fields) if (f.name == "order") switch f.kind {
			case FFun(fn): fn.expr = macro return $v{tag} + " " + ${fn.expr.expr.match(EReturn(_)) ? inner(fn.expr) : fn.expr};
			case _:
		}
		return fields;
	}
	static function inner(e:haxe.macro.Expr) return switch e.expr { case EReturn(v): v; case _: e; }
}
