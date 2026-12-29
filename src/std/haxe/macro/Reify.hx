package haxe.macro;

import haxe.macro.Expr;

/* Run-time side of "macro" quotations. */
class Reify {
	#if macro
	public static function pos(id:Int, file:String, min:Int, max:Int):Position;
	#else
	public static function pos(id:Int, file:String, min:Int, max:Int):Position
		return {file: file, min: min, max: max};
	#end

	#if macro
	static function enumPath(e:Dynamic):Null<String>;
	#end

	public static function path(parts:Array<String>, pos:Position):Expr {
		var e:Expr = null;
		for (p in parts) e = e == null ? {expr: EConst(CIdent(p)), pos: pos} : {expr: EField(e, p, Normal), pos: pos};
		return e;
	}

	/* Generated positions are not worth keeping. */
	static function isPos(v:Dynamic):Bool {
		var c = std.Type.getClass(v);
		return c != null && std.Type.getClassName(c) == "haxe.macro.Position";
	}

	/* Expression whose evaluation gives v back. */
	public static function value(v:Dynamic, pos:Position):Expr {
		inline function mk(d:ExprDef):Expr return {expr: d, pos: pos};
		return switch std.Type.typeof(v) {
			case TNull: mk(EConst(CIdent("null")));
			case TBool: mk(EConst(CIdent(v ? "true" : "false")));
			case TInt:
				var i:Int = v;
				i < 0 ? mk(EUnop(OpNeg, false, mk(EConst(CInt(Std.string(i).substr(1)))))) : mk(EConst(CInt(Std.string(i))));
			case TFloat:
				var f:Float = v;
				var s = Std.string(Math.abs(f));
				if (f != f) s = "nan";
				else if (f - f != 0) s = "inf";
				var c = mk(EConst(CFloat(s.indexOf(".") < 0 && s.indexOf("e") < 0 && f - f == 0 ? s + "." : s)));
				f < 0 || 1 / f < 0 ? mk(EUnop(OpNeg, false, c)) : c;
			case TEnum(e):
				var name = std.Type.getEnumName(e);
				#if macro
				var full = enumPath(e);
				if (full != null) name = full;
				#end
				var path = name.split(".");
				path.push(std.Type.enumConstructor(v));
				var c = Reify.path(path, pos);
				var ps:Array<Dynamic> = std.Type.enumParameters(v);
				ps.length == 0 ? c : mk(ECall(c, [for (p in ps) value(p, pos)]));
			case TClass(c):
				if (Std.isOfType(v, String)) mk(EConst(CString(v, DoubleQuotes)));
				else if (Std.isOfType(v, Array)) mk(EArrayDecl([for (x in (v : Array<Dynamic>)) value(x, pos)]));
				else if (Std.isOfType(v, haxe.ds.StringMap) || Std.isOfType(v, haxe.ds.IntMap) || Std.isOfType(v, haxe.ds.ObjectMap)) {
					var m:haxe.Constraints.IMap<Dynamic, Dynamic> = v;
					mk(EArrayDecl([for (k in m.keys()) mk(EBinop(OpArrow, value(k, pos), value(m.get(k), pos)))]));
				} else throw "Cannot convert " + v + " to expr";
			case TObject if (!Std.isOfType(v, Class) && !Std.isOfType(v, Enum)):
				mk(EObjectDecl([for (f in Reflect.fields(v)) if (!(f == "pos" && isPos(Reflect.field(v, f)))) (cast {field: f, name_pos: pos, quotes: Unquoted, expr: value(Reflect.field(v, f), pos)} : ObjectField)]));
			default: throw "Cannot convert " + v + " to expr";
		}
	}
}
