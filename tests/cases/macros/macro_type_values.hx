import haxe.macro.Context;
import haxe.macro.Expr;
class Pair<T> {}
typedef Con<@:const T> = String;
class Main {
	macro static function show(e:Expr) return macro $v{new haxe.macro.Printer().printComplexType(Context.toComplexType(Context.typeof(e)))};
	macro static function named(e:Expr) return switch Context.typeof(e) {
		case TType(_.get() => t, _): macro $v{t.name};
		case t: macro $v{haxe.macro.TypeTools.toString(t)};
	}
	macro static function keys() {
		var c = macro class X { public var a:Int; };
		var o = [Reflect.fields(c.fields[0])];
		switch (macro : Int) { case TPath(p): o.push(Reflect.fields(p)); default: }
		switch (macro : A.B<Int>) { case TPath(p): o.push(Reflect.fields(p)); default: }
		for (x in o) x.sort(Reflect.compare);
		return macro $v{o.map(x -> x.join(",")).join(" | ")};
	}
	static function main() {
		trace(show((null : Array<Float>)));
		trace(show((a:Int, ?b:String) -> a));
		trace(show((null : Pair<Map<Int, String>>)));
		trace(show((null : Con<12>)));
		trace(show((null : {var x(default, null):Int; function f(a:Int):Void;})));
		trace(named(Main));
		trace(named(haxe.ds.Option));
		trace(keys());
	}
}
