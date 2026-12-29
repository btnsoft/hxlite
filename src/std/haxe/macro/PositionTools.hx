package haxe.macro;

import haxe.display.Position.Location;
import haxe.macro.Expr;

class PositionTools {
	public static macro function here():ExprOf<Position> {
		var at = Context.currentPos(), i = Context.getPosInfos(at);
		var e = macro @:pos(at) {min: $v{i.min}, max: $v{i.max}, file: $v{i.file}};
		return Context.defined("macro") ? macro haxe.macro.Context.makePosition($e) : e;
	}

	#if macro
	public static function getInfos(p:Position):{min:Int, max:Int, file:String} return Context.getPosInfos(p);
	public static function make(inf:{min:Int, max:Int, file:String}):Position return Context.makePosition(inf);

	static function lines(p:Position):Array<Int>;

	public static function toLocation(p:Position):Location {
		var l = lines(p);
		return {
			file: new haxe.display.FsPath(Context.getPosInfos(p).file),
			range: {start: {line: l[0], character: l[1]}, end: {line: l[2], character: l[3]}}
		};
	}
	#else
	public static function getInfos(p:Position):{min:Int, max:Int, file:String} return p;
	public static function make(inf:{min:Int, max:Int, file:String}):Position return inf;
	#end
}
