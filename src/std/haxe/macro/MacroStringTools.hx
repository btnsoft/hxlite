package haxe.macro;

import haxe.macro.Expr;

class MacroStringTools {
	#if macro
	static public function formatString(s:String, pos:Position):Expr;
	static public function isFormatExpr(e:Expr):Bool
		return switch e.expr {
			case EConst(CString(_, SingleQuotes)): true;
			case _: false;
		}
	#end
	static public function toFieldExpr(sl:Array<String>, ?pos:Position):Expr
		return Reify.path(sl, pos == null ? (macro null).pos : pos);
	static public function toDotPath(pack:Array<String>, name:String):String
		return pack.length == 0 ? name : pack.join(".") + "." + name;
	static public function toComplex(path:String):ComplexType {
		var pack = path.split(".");
		return TPath({pack: pack, name: pack.pop(), params: []});
	}
}
