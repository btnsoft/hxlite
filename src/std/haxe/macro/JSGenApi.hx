package haxe.macro;

import haxe.macro.Type;

/* What a generator of JavaScript would be given; hxlite never calls one. */
typedef JSGenApi = {
	var outputFile:String;
	var types:Array<Type>;
	var main:Null<TypedExpr>;
	function generateStatement(e:TypedExpr):String;
	function generateValue(e:TypedExpr):String;
	function setTypeAccessor(callb:Type->String):Void;
	function setCurrentClass(c:ClassType):Void;
	function buildMetaData(t:BaseType):Null<TypedExpr>;
	function isKeyword(ident:String):Bool;
	function quoteString(s:String):String;
	function addFeature(f:String):Bool;
	function hasFeature(f:String):Bool;
}
