import haxe.macro.Expr;

class Main {
	macro static function element(e:Expr):Expr {
		var label = switch e.expr {
			case EFunction(_, f):
				switch f.args[0].type {
					case TPath({name:"Rest", params:[TPType(TPath(t))]}):
						t.pack.concat([t.name]).join(".");
					case other: Std.string(other);
				}
			case _: "other";
		}
		return macro $v{label};
	}

	static function main() {
		trace(element(function(...r) return r.length));
		trace(element(function(...r:Int) return r.length));
		trace(element(function(r) return r.length));
	}
}
