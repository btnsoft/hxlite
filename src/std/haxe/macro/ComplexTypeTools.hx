package haxe.macro;

import haxe.macro.Expr;

class ComplexTypeTools {
	static public function toString(c:ComplexType):String return new Printer().printComplexType(c);
	#if macro
	static public function toType(c:ComplexType):Null<haxe.macro.Type>
		return c == null ? null : Context.resolveType(c, Context.currentPos());
	#end
}
