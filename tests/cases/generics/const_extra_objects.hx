import haxe.macro.Context;
import haxe.macro.TypeTools;

typedef Label<@:const T> = String;

class Main {
	macro static function show(e)
		return macro $v{TypeTools.toString(Context.typeExpr(e).t)};

	static function main() {
		trace(show((null:Label<[(untyped 1), {a:1, "a b":'x'}, -2]>)));
		trace(show((null:Label<[untyped values[0], {nested:{text:"a\nb"}}, {}]>)));
	}
}
