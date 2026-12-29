package haxe.io;

class FPHelper {
	public static function i32ToFloat(i:Int):Float;
	public static function floatToI32(f:Float):Int;
	public static function i64ToDouble(low:Int, high:Int):Float;
	@:noCompletion public static function low(v:Float):Int;
	@:noCompletion public static function high(v:Float):Int;
	public static function doubleToI64(v:Float):haxe.Int64 return haxe.Int64.make(high(v), low(v));
}
