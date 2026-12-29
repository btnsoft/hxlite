import haxe.macro.Context;
import haxe.macro.Expr;

using haxe.macro.Tools;

class Values {
	public static macro function of(path:Expr):Expr {
		var values:Array<Expr> = [];
		switch Context.getType(path.toString()) {
			case TAbstract(_.get() => type, _) if (type.meta.has(":enum")):
				for (f in type.impl.get().statics.get()) {
					var name = f.name;
					if (f.meta.has(":enum") && f.meta.has(":impl"))
						values.push(macro $path.$name);
				}
			case _:
				Context.error("not an enum abstract", path.pos);
		}
		return macro $a{values};
	}
}
