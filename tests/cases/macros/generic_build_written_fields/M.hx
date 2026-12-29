import haxe.macro.Context;
import haxe.macro.Expr;

/* Each macro prints the fields it is given. */
class M {
	#if macro
	static function add(name:String):Field
		return {name: name, access: [APublic], pos: Context.currentPos(), kind: FFun({args: [], ret: macro :Int, expr: macro return 1})};

	static function show(what:String)
		Sys.println(what + " " + Context.getLocalClass().get().name + " " + [for (f in Context.getBuildFields()) f.name]);

	public static function first() {
		show("first");
		return Context.getBuildFields().concat([add("a1")]);
	}

	public static function second() {
		show("second");
		return Context.getBuildFields().concat([add("a2")]);
	}

	public static function drop() {
		show("drop");
		return Context.getBuildFields().filter(f -> f.name != "own");
	}

	public static function gen() {
		show("gen");
		return macro :Int;
	}
	#end
}
