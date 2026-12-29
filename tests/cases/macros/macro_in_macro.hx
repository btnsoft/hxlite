abstract A(Int) {
	public function new() this = 1;
	public macro function name(self) return macro $v{haxe.macro.TypeTools.toString(haxe.macro.Context.typeof(self))};
	@:op(a.b) macro static function get(self:haxe.macro.Expr, field:String) return macro $v{field + "!"};
}
class Main {
	static macro function one(e) return macro $e + 1;
	/* typed for the macro context too, where a macro call is only a stub */
	static function main() {
		var a = new A();
		trace(a.name(), a.foo, one(2));
	}
}
