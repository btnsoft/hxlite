class M {
	public static macro function facts(e:haxe.macro.Expr):haxe.macro.Expr {
		var out = [];
		function field(f:haxe.macro.Type.ClassField) out.push(f.name + " " + haxe.macro.TypeTools.toString(f.type) + " " + f.kind + " " + f.meta.get().map(m -> m.name + m.params.length));
		switch haxe.macro.Context.getType(haxe.macro.ExprTools.toString(e)) {
			case TInst(_.get() => c, _):
				out.push(c.name + " " + c.isFinal);
				for (f in c.fields.get()) field(f);
				for (f in c.statics.get()) field(f);
			case TAbstract(_.get() => a, _):
				out.push(a.name + " " + a.impl.get().fields.get().length);
				for (f in a.impl.get().statics.get()) field(f);
				for (f in a.from) out.push("from " + haxe.macro.TypeTools.toString(f.t));
				for (f in a.to) out.push("to " + haxe.macro.TypeTools.toString(f.t));
			case t: out.push(Std.string(t));
		}
		return macro $v{out};
	}
}
@:final class A {
	final given:Int;
	final here:Int = 2;
	@:keep var plain:Int = 1;
	var none:Int;
	public function new() given = 1;
	static final S = 3;
}
abstract Kg(Float) {
	public static inline var UNIT = "kg";
	public function new(x:Float) this = x;
	public function twice(times:Int):Float return this * times;
	@:from static function parse(s:String):Kg return new Kg(Std.parseFloat(s));
	@:to function text():String return this + UNIT;
}
enum abstract Level(Int) { var Low = 1; var High = 5; }
class Main {
	static function main() {
		for (x in (M.facts(A) : Array<String>)) trace(x);
		for (x in (M.facts(Kg) : Array<String>)) trace(x);
		for (x in (M.facts(Level) : Array<String>)) trace(x);
	}
}
