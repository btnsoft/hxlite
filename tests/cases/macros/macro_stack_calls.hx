import haxe.macro.Context;

class Main {
	#if macro
	static function text():Array<String> return [for (p in Context.getMacroStack()) Std.string(p)];
	static function deep(n:Int):Array<String> return n == 0 ? text() : deep(n - 1);
	#end
	static macro function here() return macro $v{text()};
	static macro function nested() return macro here();
	static macro function below() { var f = () -> deep(2); return macro $v{f()}; }
	static macro function typed(e:haxe.macro.Expr) { Context.typeof(e); return macro $v{text()}; }
	static macro function last() { var s = "ğüı"; return macro $v{[s].concat(text())}; }
	static function show(l:Array<String>) for (s in l) trace(s);
	static function main() {
		show(here());
		show(nested());
		show(below());
		show(typed(here()));
		show(last());
	}
}
