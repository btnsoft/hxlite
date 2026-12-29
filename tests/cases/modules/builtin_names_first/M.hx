import haxe.macro.Context;
import haxe.macro.Expr;
import haxe.macro.Type;

class M {
	public static macro function path(e:Expr):Expr {
		function name(t:BaseType)
			return t.pack.concat([t.name]).join(".");
		return macro $v{switch Context.typeof(e) {
			case TInst(_.get() => t, _): name(t);
			case TAbstract(_.get() => t, _): name(t);
			case TType(_.get() => t, _): name(t);
			case t: Std.string(t);
		}};
	}
}
