import haxe.macro.Context;
import haxe.macro.Type;
class M {
	static var log:Array<Dynamic> = [];
	static function b():haxe.macro.Expr.ComplexType {
		switch Context.getLocalType() {
			case TInst(_, [TInst(_.get() => c, ps)]): log.push(Std.string(([c.name, Std.string(c.kind), c.pack, c.module, c.meta.get().length, ps.length]:Array<Dynamic>)));
			case t: log.push(Std.string(([t]:Array<Dynamic>)));
		}
		return macro:Int;
	}
	macro public static function i() {
		for (n in ["Int", "Main.E", "Main.B", "Main.N", "Main.W", "Float", "Class", "Void", "Main.D"]) switch Context.getType(n) {
			case TAbstract(_.get() => a, _): log.push(Std.string(([n, a.impl == null, [for (m in a.meta.get()) m.name], a.impl == null ? null : a.impl.get().name + a.impl.get().statics.get().map(f -> f.name) + a.impl.get().module + a.impl.get().isPrivate + a.impl.get().pack]:Array<Dynamic>)));
			case _:
		}
		return macro $v{log.join("\n")};
	}
	macro public static function v() return macro [$v{Math.NaN}, $v{Math.POSITIVE_INFINITY}, $v{Math.NEGATIVE_INFINITY}, $v{1e300}, $v{-0.0}, $v{0.1}];
	macro public static function t(e) return macro $v{haxe.macro.ComplexTypeTools.toString(try Context.toComplexType(Context.typeof(e)) catch (e:Dynamic) null)};
	macro public static function n(e) return macro $v{Context.toComplexType(Context.typeof(e)) == null};
}
