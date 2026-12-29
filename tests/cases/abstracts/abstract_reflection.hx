import haxe.macro.Expr;
#if macro
import haxe.macro.Context;
import haxe.macro.ComplexTypeTools;
#end

abstract Num(Int) from Int {
	@:op(A++) function post():Void;

	@:op(++A) function pre():Void;

	@:op(A + B) function add(b:Num):Num;

	@:op(A - B) public static function sub(a:Num, b:Int):Num
		return 1;

	@:op(-A) function neg():Num
		return 1;

	@:op(A += B) function addTo(b:Int):Num
		return 1;

	@:op(A...B) function to(b:Int):Num
		return 1;
}

class Main {
	macro static function operators() {
		var r = [];
		switch (Context.getType("Main.Num")) {
			case TAbstract(_.get() => t, _):
				for (b in t.binops)
					r.push(b.op + " " + b.field.name);
				for (b in t.unops)
					r.push(b.op + " " + b.postFix + " " + b.field.name);
			case _:
		}
		return macro $v{r.join(", ")};
	}

	macro static function position(e:Expr) {
		var c = Type.getClass(e.pos);
		return macro $v{Type.getClassName(c) + " " + Type.getInstanceFields(c).length};
	}

	macro static function quoted() {
		var ct = Context.toComplexType(Context.getType("Int"));
		return macro $v{ct};
	}

	macro static function printed() {
		var l = [
			macro :Int->Int,
			macro :(?a:Int) -> Int,
			macro :(a:Int) -> Int,
			macro :(a:Int, ?b:String) -> Int,
			macro :(Int->Int)->Int,
			macro :Array<Int->Void>
		];
		l.push(TFunction([], TFunction([], macro :Int)));
		return macro $v{l.map(ComplexTypeTools.toString).join(" | ")};
	}

	static function main() {
		trace(operators());
		trace(position(1));
		trace(quoted());
		trace(printed());
	}
}
