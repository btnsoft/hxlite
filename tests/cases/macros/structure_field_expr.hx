import haxe.macro.Context;
import haxe.macro.Type;

typedef Walker = {
	function hasNext():Bool;
	var size:Int;
	@:optional function reset(?hard:Bool):Void;
}

class Main {
	static macro function inspect() {
		var out = [];
		for (t in [Context.getType("Main.Walker"), Context.typeof(macro {a: 1, f: (x:Int) -> x})])
			switch Context.follow(t) {
				case TAnonymous(_.get() => a):
					for (f in a.fields) {
						var expr = f.expr();
						out.push(f.name + ":" + (expr == null));
					}
				case _:
			}
		out.sort(Reflect.compare);
		return macro $v{out.join(" ")};
	}

	static function main() {
		trace(inspect());
	}
}
