import haxe.macro.Context;
import haxe.macro.Expr;
import haxe.macro.Type;

class Late {
	static var round = 0;

	public static macro function start() {
		Context.onAfterTyping(all -> {
			var names = [for (t in all) nameOf(t)].filter(n -> n == "Main" || StringTools.startsWith(n, "Made"));
			round++;
			if (round < 3)
				define("Made" + round);
			else if (round == 3)
				define("MadeLast", names.join(" "));
		});
		return macro {};
	}

	#if macro
	static function nameOf(t:ModuleType)
		return switch t {
			case TClassDecl(c): c.get().name;
			case _: "";
		}

	static function define(name:String, ?text:String) {
		var fields = text == null ? [] : (macro class { static function __init__() trace($v{text}); }).fields;
		Context.defineType({pos: Context.currentPos(), pack: [], name: name, kind: TDClass(), fields: fields, meta: [{name: ":keep", pos: Context.currentPos()}]});
	}
	#end
}
